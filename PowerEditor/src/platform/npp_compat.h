// npp_compat.h — the Linux build seam for the Notepad++ Windows coupling.
//
// WHAT THIS IS
// ------------
// On Linux this header *replaces* <windows.h>.  It provides just enough of the
// Win32 world for the Notepad++ headers to get past type parsing and to reach
// the actual API calls, and every one of those API calls is turned into a loud,
// greppable compile error:
//
//     error: 'CreateWindowExW' is deprecated: npp-port: CreateWindowExW has no
//            Linux replacement yet
//
// The message always starts with the fixed prefix "npp-port:", so that the
// burn-down metric is a plain `grep -c 'npp-port:'` over compiler output.
//
// WHAT IT DELIBERATELY DOES NOT DO
// --------------------------------
// * It does NOT define the WM_* / GWL_* / MB_* / BS_* / CB_* / LV_* / WS_* style
//   constants.  Those stay undefined on purpose: a TU that reaches for WM_SIZE
//   fails with "'WM_SIZE' was not declared in this scope", which is a perfectly
//   good coupling signal and one that does not need a hand-maintained table of
//   several hundred magic numbers to stay in sync with the Windows SDK.
//
//   (The deliberate exceptions are the value idioms below — RGB, MAKELONG,
//   LOWORD, HIWORD, MAKEWPARAM, MAKELPARAM, GET_X_LPARAM, GET_Y_LPARAM,
//   TRUE, FALSE, MAX_PATH and friends.  They carry no Win32 semantics of their
//   own, they only pack and unpack values, so defining them lets the
//   translation units reach the calls that actually matter.)
//
// * It does NOT implement anything.  There is no working CreateWindowExW here.
//   A call must fail, loudly, at compile time — never succeed silently and
//   never be papered over with a stub that returns zero.
//
// * It does NOT include anything from the rest of Notepad++.  The seam is
//   self-contained on purpose: it must be usable from a scratch translation
//   unit in a test script without dragging the whole application in.
//
// * It does NOT change the product build.  Nothing in the shipped Windows
//   build includes this file, and nothing in the shipped Windows build is
//   changed by it.  The seam is only reachable when
//   "-I PowerEditor/src/platform/compat" is on the include path, which makes
//   every `#include <windows.h>` in the tree resolve to
//   PowerEditor/src/platform/compat/windows.h, which in turn includes this
//   file.
//
// THE TWO COUNTERS BELONG TOGETHER
// --------------------------------
// "npp-port:" hits and "total errors" are two halves of one measurement:
//
//   * total errors  = how badly the file fails to build on Linux at all;
//   * npp-port hits = how many of those failures are *specifically* the
//                     missing-Win32-API kind.
//
// A file that dies early on an undeclared WM_* constant reports fewer
// npp-port: hits than it really has Win32 coupling, because the compiler
// never got as far as the calls.  The burn-down tool prints both counters
// side by side for exactly that reason; the npp-port count alone is a lower
// bound, never the whole truth.
//
// COMPILER SUPPORT
// -----------------
// Every Win32 function below carries the GNU error attribute
//
//     __attribute__((error("npp-port: <name> has no Linux replacement yet")))
//
// so that a translation unit which merely *declares* things still compiles,
// and only a real *call* fails, with our message.
//
// That attribute alone is not enough, because GCC parses it and then ignores
// it ("warning: 'error' attribute ignored [-Wattributes]") -- it is a Clang
// feature.  On such a compiler each function is additionally a function
// template whose body carries a dependent static_assert with the same
// "npp-port:" prefix and the same function name.  A template body is only
// instantiated when the function is called, so the "only a real call fails"
// property is preserved on that path too, and the compile-time check is a
// static_assert instead of an attribute.
//
// Which of the two paths is active is recorded in NPP_PORT_ACTIVE_PATH and is
// printed by the burn-down tool.  On GCC (the compiler this port is developed
// with) the active path is "static_assert"; on Clang it is "attribute(error)".
//
// SAFETY
// ------
// Safe to include twice (include guard), and it pulls in nothing from the rest
// of Notepad++.
//
// This file is part of the Linux port of Notepad++ (see port/PORT-PLAN.md).

#ifndef NPP_COMPAT_H
#define NPP_COMPAT_H

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <type_traits>

// ---------------------------------------------------------------------------
// Which path is active?
// ---------------------------------------------------------------------------

// Which compiler is this?
//
// The probes live in macro bodies on purpose: a macro body is not expanded
// where it is written, but the preprocessor re-scans the expansion inside the
// #if below.
//
// The important bit is that __has_attribute(error) is NOT a usable probe:
// GCC answers "yes" to it, and then ignores the attribute altogether
// ("warning: 'error' attribute ignored [-Wattributes]").  Only Clang
// implements the attribute for real, so Clang is what gets detected here.
#define NPP_PORT_COMPILER_CLANG_PROBE __clang__

#if defined(NPP_PORT_COMPILER_CLANG_PROBE)
#  if NPP_PORT_COMPILER_CLANG_PROBE
#    define NPP_PORT_COMPILER_IS_CLANG 1
#  endif
#endif

#ifndef NPP_PORT_COMPILER_IS_CLANG
#  define NPP_PORT_COMPILER_IS_CLANG 0
#endif

#if NPP_PORT_COMPILER_IS_CLANG
//   Clang honours __attribute__((error(...))) on a function declaration.
#  define NPP_PORT_HAS_ERROR_ATTRIBUTE 1
#else
//   GCC parses the attribute but ignores it, so the static_assert fallback is
//   the path that actually fires there.  The attribute is still attached to
//   every declaration (see below), so the declaration always carries the
//   "npp-port:" message.
#  define NPP_PORT_HAS_ERROR_ATTRIBUTE 0
#endif

#if NPP_PORT_HAS_ERROR_ATTRIBUTE
#  define NPP_PORT_ACTIVE_PATH "attribute(error)"
#else
#  define NPP_PORT_ACTIVE_PATH "static_assert"
#endif

namespace npp_port {

// Dependent false: only usable inside a template, so that a static_assert
// written with it is checked at instantiation time and not at definition time.
template <typename T>
struct dependent_false : std::false_type {};

// The value a fallback-path function returns once its static_assert has been
// passed (which cannot happen: the static_assert always fires first).
template <typename R>
inline R unsupported_result()
{
    return R();
}

template <>
inline void unsupported_result<void>()
{
}

}  // namespace npp_port

// ---------------------------------------------------------------------------
// The declaration macros.
//
// Usage:  NPP_PORT_DECL(return type, name, (parameter list))
//         NPP_PORT_DECL_VOID(name, (parameter list))
//
// The parameter list is passed as a single macro argument (parenthesised) so
// that the commas inside it do not split the argument list.
//
// On the attribute path these expand to a plain declaration carrying the error
// attribute; on the fallback path they expand to a function template whose
// body holds the static_assert.
//
// Convention: the macro supplies the terminating semicolon, so a call site
// never has to add one; a redundant ';' is a legal empty declaration.
// ---------------------------------------------------------------------------

// Every declaration carries the GNU error attribute with the "npp-port:"
// message, exactly as the design asks.  On a compiler that honours it
// (Clang), that attribute alone is the mechanism.
//
// On a compiler that parses but ignores it (GCC), the attribute is kept -- so
// that the declaration still spells the message out -- and the dependent
// static_assert below is what actually stops the call.  A function template
// is only instantiated when it is called, so the "only a real call fails"
// property holds on that path too.
#if NPP_PORT_HAS_ERROR_ATTRIBUTE

#  define NPP_PORT_DECL(ret, name, ...)                                            \
      extern ret name __VA_ARGS__                                                   \
          __attribute__((error("npp-port: " #name " has no Linux replacement yet")));

#  define NPP_PORT_DECL_VOID(name, ...)                                            \
      extern void name __VA_ARGS__                                                  \
          __attribute__((error("npp-port: " #name " has no Linux replacement yet")));

#else

// The declaration carries the error attribute; the definition below it does
// not (a compiler rejects attributes on a function definition).  The
// static_assert in the definition is what fires on a compiler that ignores
// the attribute, and it fires at the point of the call, because a function
// template is only instantiated when it is used.
#  define NPP_PORT_DECL(ret, name, ...)                                            \
      template <typename NppPortT = void>                                          \
      ret name __VA_ARGS__                                                          \
          __attribute__((error("npp-port: " #name " has no Linux replacement yet")));\
      template <typename NppPortT>                                                  \
      inline ret name __VA_ARGS__                                                  \
      {                                                                             \
          static_assert(::npp_port::dependent_false<NppPortT>::value,                \
                        "npp-port: " #name " has no Linux replacement yet");         \
          return ::npp_port::unsupported_result<ret>();                             \
      }

#  define NPP_PORT_DECL_VOID(name, ...)                                            \
      template <typename NppPortT = void>                                          \
      void name __VA_ARGS__                                                         \
          __attribute__((error("npp-port: " #name " has no Linux replacement yet")));\
      template <typename NppPortT>                                                  \
      inline void name __VA_ARGS__                                                  \
      {                                                                             \
          static_assert(::npp_port::dependent_false<NppPortT>::value,                \
                        "npp-port: " #name " has no Linux replacement yet");         \
      }

#endif

// The single-function form of the same mechanism.
#define NPP_PORT_NO_REPLACEMENT(name)                                               \
    __attribute__((error("npp-port: " #name " has no Linux replacement yet")))

// ---------------------------------------------------------------------------
// Calling conventions.
//
// The Windows calling conventions have no meaning on Linux (the SysV ABI is
// the only one there), so they all expand to nothing.  They still have to
// exist, because the Notepad++ sources spell them out — 81 times — in the
// signatures of their own callbacks.
// ---------------------------------------------------------------------------

#ifndef WINAPI
#  define WINAPI
#endif
#ifndef APIENTRY
#  define APIENTRY
#endif
#ifndef CALLBACK
#  define CALLBACK
#endif
#ifndef STDAPI
#  define STDAPI
#endif
#ifndef STDAPICALLTYPE
#  define STDAPICALLTYPE
#endif
#ifndef WINGDIAPI
#  define WINGDIAPI
#endif
#ifndef NTDDIAPI
#  define NTDDIAPI
#endif

// ---------------------------------------------------------------------------
// Scalar types
// ---------------------------------------------------------------------------

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned char UCHAR;
typedef unsigned short WORD;
typedef unsigned int DWORD;
typedef unsigned int UINT;
typedef int INT;
typedef long LONG;
typedef unsigned long ULONG;
typedef int HRESULT;
typedef void VOID;

typedef wchar_t WCHAR;
typedef wchar_t TCHAR;  // the port keeps wchar_t (UTF-32 on Linux), see D6
typedef char CHAR;

typedef unsigned short ATOM;

typedef std::size_t SIZE_T;
typedef long SSIZE_T;
typedef std::uintptr_t UINT_PTR;
typedef std::intptr_t INT_PTR;
typedef std::uintptr_t DWORD_PTR;
typedef std::uintptr_t ULONG_PTR;
typedef std::intptr_t LONG_PTR;

// On Windows these are pointer-sized (UINT_PTR / LONG_PTR), so that a call
// that passes a pointer as a message parameter does not produce a
// "loses precision" error on a 64-bit build.
typedef UINT_PTR WPARAM;
typedef LONG_PTR LPARAM;
typedef LONG_PTR LRESULT;

typedef DWORD COLORREF;
typedef DWORD *LPDWORD;
typedef int *LPINT;
typedef long *LPLONG;
typedef WORD *LPWORD;
typedef BYTE *LPBYTE;
typedef float *LPFLOAT;
typedef COLORREF *LPCOLORREF;
typedef BOOL *LPBOOL;
typedef const char *LPCSTR;
typedef char *LPSTR;
typedef const wchar_t *LPCWSTR;
typedef wchar_t *LPWSTR;
typedef wchar_t *PWSTR;
typedef void *LPVOID;
typedef void **PPVOID;
typedef void *PVOID;
typedef BYTE *PBYTE;
typedef char *PSTR;
typedef const TCHAR *LPCTSTR;
typedef TCHAR *LPTSTR;
typedef SIZE_T *PSIZE_T;
typedef DWORD_PTR *PDWORD_PTR;

#ifndef TRUE
#  define TRUE 1
#endif
#ifndef FALSE
#  define FALSE 0
#endif

#ifndef MAX_PATH
#  define MAX_PATH 260
#endif

// ---------------------------------------------------------------------------
// Opaque handles
// ---------------------------------------------------------------------------

typedef void *HWND;
typedef void *HDC;
typedef void *HINSTANCE;
typedef void *HMODULE;
typedef void *HMENU;
typedef void *HICON;
typedef void *HCURSOR;
typedef void *HBITMAP;
typedef void *HBRUSH;
typedef void *HFONT;
typedef void *HPEN;
typedef void *HRGN;
typedef void *HANDLE;
typedef void *HGLOBAL;
typedef void *HLOCAL;
typedef void *HRSRC;
typedef void *HDROP;
typedef void *HACCEL;
typedef void *HMONITOR;
typedef void *HGDIOBJ;
typedef void *HENHMETAFILE;
typedef void *HDEVINFO;
typedef void *HSZ;
typedef void *HHOOK;
typedef void *HDWP;
typedef void *HKEY;
typedef void *HIMAGELIST;
typedef void *HTREEITEM;
typedef void *HIMC;
typedef void *HTHEME;
typedef void *HCRYPTPROV;
typedef void *HCRYPTHASH;
typedef void *HCRYPTMSG;
typedef void *HCERTSTORE;
typedef void *PCCERT_CONTEXT;
typedef void *PCMSG_SIGNER_INFO;
typedef void *HDPI_AWARENESS_CONTEXT;
typedef void *DPI_AWARENESS_CONTEXT;
typedef long LCID;

typedef HGDIOBJ HPALETTE;
typedef HINSTANCE HINST;

typedef HWND *PHWND;
typedef HDC *PHDC;
typedef HICON *PHICON;
typedef HBRUSH *PHBRUSH;
typedef HFONT *PHFONT;
typedef HBITMAP *PHBITMAP;
typedef HGDIOBJ *PHGDIOBJ;
typedef void **PHANDLE;

// ---------------------------------------------------------------------------
// Forward declarations of the structures whose pointers are used in the
// signatures below (the definitions follow further down).
// ---------------------------------------------------------------------------

struct MSG;
struct GUID;


// ---------------------------------------------------------------------------
// Callback types
// ---------------------------------------------------------------------------

typedef int (*PROC)(void);
typedef int (*FARPROC)(void);
typedef LRESULT (CALLBACK *WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef BOOL (CALLBACK *WNDPROC_EX)(HWND, UINT, WPARAM, LPARAM, int *);
typedef BOOL (CALLBACK *PMESSAGEPROC)(HWND, UINT, WPARAM, LPARAM, LRESULT *);
typedef BOOL (CALLBACK *DLGPROC)(HWND, UINT, WPARAM, LPARAM);
typedef LRESULT (CALLBACK *HOOKPROC)(int, WPARAM, LPARAM);
typedef void (CALLBACK *TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
typedef LRESULT (CALLBACK *SUBCLASSPROC)(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
typedef BOOL (CALLBACK *ENUMPROC)(HWND, LPARAM);
typedef DWORD (CALLBACK *LPTHREAD_START_ROUTINE)(void *);
typedef VOID (CALLBACK *APC)(void);
typedef int (CALLBACK *PFNTVCOMPARE)(LPARAM, LPARAM, LPARAM);
typedef int (CALLBACK *PFNHOOKPROC)(int, WPARAM, LPARAM);

// ---------------------------------------------------------------------------
// Common structures
// ---------------------------------------------------------------------------

struct POINT
{
    LONG x;
    LONG y;
};

struct SIZE
{
    LONG cx;
    LONG cy;
};

struct RECT
{
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};

struct MSG
{
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
};

struct WNDCLASS
{
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCSTR lpszMenuName;
    LPCSTR lpszClassName;
};

struct WNDCLASSEX
{
    UINT cbSize;
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCSTR lpszMenuName;
    LPCSTR lpszClassName;
    HICON hIconSm;
};

struct TEXTMETRIC
{
    LONG tmHeight;
    LONG tmAscent;
    LONG tmDescent;
    LONG tmInternalLeading;
    LONG tmExternalLeading;
    LONG tmAveCharWidth;
    LONG tmMaxCharWidth;
    LONG tmWeight;
    LONG tmOverhang;
    LONG tmDigitizedAspectX;
    LONG tmDigitizedAspectY;
    char tmFirstChar;
    char tmLastChar;
    char tmDefaultChar;
    char tmBreakChar;
    BYTE tmItalic;
    BYTE tmUnderlined;
    BYTE tmStrikeOut;
    BYTE tmPitchAndFamily;
    BYTE tmCharSet;
};

typedef TEXTMETRIC TEXTMETRICW;
typedef int (CALLBACK *FONTENUMPROC)(const TEXTMETRIC *, LPARAM, LPARAM, LPARAM);
typedef int (CALLBACK *FONTENUMPROCW)(const TEXTMETRICW *, LPARAM, LPARAM, LPARAM);

struct LOGFONT
{
    LONG lfHeight;
    LONG lfWidth;
    LONG lfEscapement;
    LONG lfOrientation;
    LONG lfWeight;
    BYTE lfItalic;
    BYTE lfUnderline;
    BYTE lfStrikeOut;
    BYTE lfCharSet;
    BYTE lfOutPrecision;
    BYTE lfClipPrecision;
    BYTE lfQuality;
    BYTE lfPitchAndFamily;
    WCHAR lfFaceName[32];
};

typedef LOGFONT LOGFONTW;

struct BITMAP
{
    LONG bmType;
    LONG bmWidth;
    LONG bmHeight;
    LONG bmWidthBytes;
    BYTE bmPlanes;
    BYTE bmBitsPixel;
    DWORD bmBits;
};

struct BITMAPINFOHEADER
{
    DWORD biSize;
    LONG biWidth;
    LONG biHeight;
    WORD biPlanes;
    WORD biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG biXPelsPerMeter;
    LONG biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
};

struct RGBQUAD
{
    BYTE rgbBlue;
    BYTE rgbGreen;
    BYTE rgbRed;
    BYTE rgbReserved;
};

struct BITMAPINFO
{
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD bmiColors[1];
};


struct PAINTSTRUCT
{
    HDC hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
};

struct MENUITEMINFO
{
    UINT cbSize;
    UINT fMask;
    UINT fType;
    UINT fState;
    UINT wID;
    HMENU hSubMenu;
    HINSTANCE hInst;
    HBITMAP hbmpChecked;
    HBITMAP hbmpUnchecked;
    void *dwItemData;
    void *dwTypeData;
    UINT cch;
    HBITMAP hbmpItem;
};

struct NMHDR
{
    HWND hwndFrom;
    UINT idFrom;
    UINT code;
};

struct COMBOBOXINFO
{
    UINT cbSize;
    RECT rcItem;
    RECT rcButton;
    HDC hdcCombo;
    HWND hwndItem;
    LONG iString;
    LONG iCurSel;
    LONG iTop;
    LONG iPage;
    LONG iMin;
    LONG iMax;
};

struct GUID
{
    unsigned long Data1;
    unsigned short Data2;
    unsigned short Data3;
    unsigned char Data4[8];
};

typedef MSG *LPMSG;
typedef GUID *PCGUID;
typedef const GUID *REFGUID;

typedef GUID CLSID;
typedef GUID IID;
typedef const IID *REFIID;
typedef const CLSID *REFCLSID;
typedef const GUID *LPCGUID;

struct NOTIFYICONDATA
{
    DWORD cbSize;
    HWND hWnd;
    UINT uID;
    UINT uFlags;
    UINT uCallbackMessage;
    HICON hIcon;
    WCHAR szTip[128];
    DWORD dwState;
    DWORD dwStateMask;
    WCHAR szInfo[256];
    union
    {
        UINT uTimeout;
        UINT uVersion;
    };
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID guidItem;
    HICON hBalloonIcon;
};

struct ACCEL
{
    BYTE fVirt;
    BYTE fKey;
    WORD fCmd;
};

struct ICONINFO
{
    BOOL fIcon;
    DWORD xHotspot;
    DWORD yHotspot;
    HICON hbmMask;
    HICON hbmColor;
};

struct MINMAXINFO
{
    POINT ptReserved;
    POINT ptMaxSize;
    POINT ptMaxPosition;
    POINT ptMinTrackSize;
    POINT ptMaxTrackSize;
};

struct MONITORINFO
{
    DWORD cbSize;
    RECT rcMonitor;
    RECT rcWork;
    DWORD dwFlags;
};

struct NONCLIENTMETRICS
{
    UINT cbSize;
    int iPaddedBorderWidth;
    int iWidth;
    int iHeight;
    int iCaptionHeight;
    int iScrollWidth;
    int iScrollHeight;
    int iSmCaptionWidth;
    int iSmCaptionHeight;
    int iMenuWidth;
    int iMenuHeight;
    int iStatusHeight;
    int iReserved;
};

struct MEASUREITEMSTRUCT
{
    UINT CtlType;
    UINT CtlID;
    UINT itemID;
    UINT itemData;
    int cy;
};

struct DRAWITEMSTRUCT
{
    UINT CtlType;
    UINT CtlID;
    HINSTANCE hinst;
    HWND hwndItem;
    HDC hDC;
    RECT rcItem;
    UINT itemID;
    UINT itemState;
    void *itemData;
};

struct SCROLLINFO
{
    UINT cbSize;
    UINT fMask;
    int nMin;
    int nMax;
    UINT nPage;
    int nPos;
    int nTrackPos;
};

struct SCROLLBARINFO
{
    UINT cbSize;
    RECT rcScrollBar;
    int xyThumbTop;
    int xyThumbBottom;
    int xyThumbLeft;
    int xyThumbRight;
    int fScrollInfo;
};

struct TBBUTTON
{
    int iBitmap;
    int idCommand;
    BYTE fsState;
    BYTE fsStyle;
    BYTE bReserved[6];
    DWORD_PTR dwData;
    INT_PTR iString;
};

struct TBADDBITMAP
{
    HINSTANCE hInst;
    UINT nID;
    HBITMAP hBitmap;
    int cx;
    int cy;
};

struct TOOLINFO
{
    UINT cbSize;
    HWND hwnd;
    UINT uFlags;
    LPWSTR lpszToolTip;
    RECT rect;
    HINSTANCE hinst;
    LPVOID lParam;
    LPWSTR lpszReserved;
};

struct TPMPARAMS
{
    UINT cbSize;
    DWORD dwFlags;
    RECT rcExclude;
    LPVOID lParam;
};

struct TRACKMOUSEEVENT
{
    DWORD cbSize;
    DWORD dwFlags;
    HWND hwndTrack;
    DWORD dwHoverTime;
};

struct TCHITTESTINFO
{
    POINT pt;
    UINT flags;
};

struct TCITEM
{
    UINT mask;
    DWORD dwState;
    DWORD dwStateEx;
    LPWSTR pszText;
    int cchTextMax;
    int iImage;
    LPARAM lParam;
};

struct LVITEM
{
    UINT mask;
    int iItem;
    int iSubItem;
    UINT state;
    UINT stateMask;
    LPWSTR pszText;
    int cchTextMax;
    int iImage;
    LPARAM lParam;
    int iIndent;
    int iGroupId;
    UINT cColumns;
    LPWSTR puColumns;
};

struct LV_COLUMN
{
    UINT mask;
    int fmt;
    int cx;
    LPWSTR pszText;
    int cchTextMax;
    int iSubItem;
    int iImage;
    int iOrder;
};

typedef LV_COLUMN LVCOLUMN;

struct LVGROUP
{
    UINT cbSize;
    LPWSTR pszHeader;
    int cchHeader;
    LPWSTR pszSubHeader;
    int cchSubHeader;
    int iImage;
    UINT uFlags;
    UINT mask;
    void *pvSubHeader;
    POINT ptSubHeader;
    COLORREF clrText;
    COLORREF clrTextBk;
};

struct LVITEMINDEX
{
    int iItem;
    int iSubItem;
};

struct REBARBANDINFO
{
    UINT cbSize;
    UINT iBand;
    LPWSTR pszText;
    int cxMinChild;
    int cyMinChild;
    UINT wStyle;
    LPWSTR lpSubBar;
    BOOL fNeedHdcScroll;
    BOOL fChildID;
    UINT uBandID;
    DWORD dwReserved;
    DWORD dwMask;
};

struct SHELLEXECUTEINFO
{
    DWORD cbSize;
    ULONG fMask;
    HWND hwnd;
    LPCWSTR lpVerb;
    LPCWSTR lpFile;
    LPCWSTR lpParameters;
    LPCWSTR lpDirectory;
    int nShow;
    HINSTANCE hInstApp;
    LPVOID lpIDList;
    LPCWSTR lpClass;
    HKEY hkeyClass;
    DWORD dwHotKey;
    union
    {
        HANDLE hIcon;
        HANDLE hMonitor;
    };
    HANDLE hProcess;
};

struct COMDLG_FILTERSPEC
{
    LPCWSTR pszName;
    LPCWSTR pszSpec;
};

struct HIGHCONTRASTW
{
    UINT cbSize;
    DWORD dwFlags;
    COLORREF lpszColorScheme;
};

struct INITCOMMONCONTROLSEX
{
    UINT dwSize;
    DWORD dwICC;
};

struct DLGTEMPLATE
{
    DWORD style;
    DWORD dwExtendedStyle;
    WORD cdit;
    short x;
    short y;
    short cx;
    short cy;
};

struct CWPSTRUCT
{
    LPMSG lpmsg;
    WPARAM wParam;
    LPARAM lParam;
};

struct QOCINFO
{
    UINT cbSize;
    DWORD flags;
};

struct EXCEPTION_POINTERS
{
    void *ExceptionRecord;
    void *ContextRecord;
};

struct SYSTEMTIME
{
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
};

struct FILETIME
{
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
};

struct LARGE_INTEGER
{
    DWORD LowPart;
    LONG HighPart;
};

struct ULARGE_INTEGER
{
    DWORD LowPart;
    DWORD HighPart;
};

struct WIN32_FILE_ATTRIBUTE_DATA
{
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
};

struct WIN32_FIND_STREAM_DATA
{
    DWORD StreamSize;
    char cStreamName[512];
};

struct FILE_NOTIFY_INFORMATION
{
    DWORD NextEntryOffset;
    DWORD Action;
    DWORD FileNameLength;
    WCHAR FileName[1];
};

struct OVERLAPPED
{
    UINT_PTR Internal;
    UINT_PTR InternalHigh;
    DWORD Offset;
    DWORD OffsetHigh;
    HANDLE hEvent;
};

struct SECURITY_DESCRIPTOR
{
    DWORD Revision;
    DWORD Control;
    DWORD Owner;
    DWORD Group;
    DWORD Acl;
    DWORD Sacl;
};

struct SECURITY_ATTRIBUTES
{
    DWORD nLength;
    LPVOID lpSecurityDescriptor;
    BOOL bInheritHandle;
};

typedef SECURITY_ATTRIBUTES *LPSECURITY_ATTRIBUTES;

struct CERT_INFO
{
    DWORD dwVersion;
    DWORD dwSerialNumber;
    void *pIssuer;
    void *pSubject;
    void *pKeyUsage;
    void *pExtendedKeyUsage;
    void *pCertificate;
    void *pPrivateKey;
    void *pTrustList;
    void *pSignature;
};

struct WINTRUST_FILE_INFO
{
    DWORD cbStruct;
    LPCWSTR pcwszFilePath;
    HANDLE hFile;
    PCGUID pSigners;
};

struct WINTRUST_DATA
{
    DWORD cbStruct;
    LPVOID pPolicyCallbackData;
    LPCGUID pSIPClientData;
    DWORD dwUIChoice;
    DWORD fdwRevocationChecks;
    DWORD dwUnionChoice;
    union
    {
        HWND hwnd;
        struct
        {
            HANDLE hFile;
            LPCWSTR pwszFilePath;
        } hFile;
    };
    DWORD dwStateAction;
    HANDLE hWVTStateData;
    void *pwszURLReference;
    DWORD dwProvFlags;
    DWORD dwUIContext;
    void *pSignatureSettings;
};

typedef void *PIMAGE_DOS_HEADER;
typedef void *PIMAGE_NT_HEADERS;
typedef void *PIMAGE_THUNK_DATA;
typedef void IMAGE_THUNK_DATA;

typedef size_t rsize_t;
typedef void *PSID;
typedef void *PSID_IDENTIFIER_AUTHORITY;
typedef int TOKEN_INFORMATION_CLASS;
typedef void *PAPPLICATION_RESTART_SETTINGS;
typedef void *PICONINFO;
typedef void *PSECURITY_DESCRIPTOR;
typedef void *PTOKEN_PRIVILEGES;
typedef void *PVOID_;

struct TVITEM
{
    UINT mask;
    HTREEITEM hItem;
    UINT state;
    UINT stateMask;
    LPWSTR pszText;
    int cchTextMax;
    int iImage;
    LPARAM lParam;
    int cColumns;
    LPWSTR puColumns;
};

struct TVHITTESTINFO
{
    POINT pt;
    UINT flags;
    HTREEITEM hItem;
};


typedef void *HANDLE_PTR;
typedef void *_locale_t;
typedef std::uintptr_t uintptr_t;


struct WIN32_FIND_DATAW
{
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    WCHAR cFileName[MAX_PATH];
    WCHAR cAlternateFileName[14];
};

struct SYSTEM_INFO
{
    WORD wProcessorArchitecture;
    WORD wReserved;
    DWORD dwPageSize;
    void *lpMinimumApplicationAddress;
    void *lpMaximumApplicationAddress;
    DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD wProcessorLevel;
    WORD wProcessorRevision;
};

struct OSVERSIONINFOW
{
    DWORD dwOSVersionInfoSize;
    DWORD dwMajorVersion;
    DWORD dwMinorVersion;
    DWORD dwBuildNumber;
    DWORD dwPlatformId;
    WCHAR szCSDVersion[128];
};

struct FLASHWINFO
{
    UINT cbSize;
    HWND hwnd;
    DWORD dwFlags;
    UINT uCount;
    DWORD dwTimeout;
};

struct WINDOWPLACEMENT
{
    UINT length;
    UINT flags;
    UINT showCmd;
    POINT ptMinPosition;
    POINT ptMaxPosition;
    RECT rcNormalPosition;
};

typedef struct
{
    BYTE bBlue;
    BYTE bGreen;
    BYTE bRed;
    BYTE bReserved;
} BLENDFUNCTION;

struct SHFILEOPSTRUCTW
{
    HWND hwnd;
    UINT wFunc;
    LPCWSTR pFrom;
    LPCWSTR pTo;
    FILETIME *pfAnyOperationsAborted;
    void *hNameMappings;
    LPCWSTR lpszProgressTitle;
    DWORD dwFlags;
    BOOL fAnyOperationsAborted;
    void *hCopyMove;
    void *hProgress;
    DWORD dwTimeout;
};

struct TASKDIALOGCONFIG
{
    UINT cbSize;
    HWND hwndParent;
    HINSTANCE hInstance;
    LPCWSTR pszWindowTitle;
    union
    {
        HICON hMainIcon;
        LPCWSTR pszMainIcon;
    };
    LPCWSTR pszMainInstruction;
    LPCWSTR pszContent;
    DWORD dwFlags;
    int cButtons;
    const struct TASKDIALOGBUTTON *pButtons;
    int cRadioButtons;
    const struct TASKDIALOGBUTTON *pRadioButtons;
    int cCheckBoxControls;
    const struct TASKDIALOGBUTTON *pDefaults;
    UINT_PTR lpTaskData;
    void *pfCallback;
    void *pvCallbackData;
    int cxWidth;
};

typedef long LSTATUS;
typedef DWORD REGSAM;
typedef unsigned long long ULONGLONG;
typedef unsigned long long DWORD64;
typedef int GA_FLAGS;
typedef int GET_FILEEX_INFO_LEVELS;
typedef void *LPUNKNOWN;
typedef void *LPITEMIDLIST;
typedef void IBindCtx;

typedef BOOL (CALLBACK *MONITORENUMPROC)(HMONITOR, HDC, RECT *, LPARAM);

struct PROCESSENTRY32W
{
    DWORD dwSize;
    DWORD cntUsage;
    DWORD th32ProcessID;
    DWORD th32DefaultHeapID;
    DWORD th32ModuleID;
    DWORD cntThreads;
    DWORD th32ParentProcessID;
    LONG pcPriClassBase;
    DWORD dwFlags;
    WCHAR szExeFile[MAX_PATH];
};

struct TASKDIALOGBUTTON
{
    int cxWidth;
    HINSTANCE hInstance;
    int iButtonId;
    int iBitmapResourceId;
    int iButtonResourceId;
    LPWSTR pszText;
    int cchText;
};

typedef HANDLE *LPHANDLE;
typedef HKEY *PHKEY;
typedef RECT *LPRECT;
typedef const RECT *LPCRECT;
typedef POINT *LPPOINT;
typedef SIZE *LPSIZE;
typedef const void *LPCVOID;
typedef DWORD *PDWORD;
typedef SYSTEMTIME *LPSYSTEMTIME;
typedef OVERLAPPED *LPOVERLAPPED;
typedef WINDOWPLACEMENT *LPWINDOWPLACEMENT;
typedef TVITEM *LPTVITEM;
typedef TBBUTTON *LPTBBUTTON;
typedef WIN32_FIND_DATAW *LPWIN32_FIND_DATAW;
typedef PROCESSENTRY32W *LPPROCESSENTRY32W;
typedef OSVERSIONINFOW *LPOSVERSIONINFOW;
typedef MONITORINFO *LPMONITORINFO;
typedef TEXTMETRICW *LPTEXTMETRICW;
typedef TEXTMETRIC *LPTEXTMETRIC;
typedef SYSTEM_INFO *LPSYSTEM_INFO;
typedef WIN32_FIND_STREAM_DATA *LPWIN32_FIND_STREAM_DATA;
typedef SCROLLINFO *PSCROLLINFO;
typedef MENUITEMINFO *PMENUITEMINFO;
typedef COMBOBOXINFO *PCOMBOBOXINFO;
typedef BITMAPINFO *LPBITMAPINFO;
typedef REBARBANDINFO *LPREBARBANDINFO;
typedef TOOLINFO *PTOOLINFO;
typedef TCITEM *PTCITEM;
typedef LVITEM *PLVITEM;
typedef LVGROUP *PLVGROUP;
typedef LV_COLUMN *PLVCOLUMN;
typedef LVITEMINDEX *PLVITEMINDEX;
typedef TPMPARAMS *PTPMPARAMS;
typedef TRACKMOUSEEVENT *PTRACKMOUSEEVENT;
typedef TCHITTESTINFO *PTCHITTESTINFO;
typedef WNDCLASS *PWNDCLASS;
typedef WNDCLASSEX *PWNDCLASSEX;
typedef FLASHWINFO *PFLASHWINFO;
typedef WINDOWPLACEMENT *PWINDOWPLACEMENT;
typedef SHFILEOPSTRUCTW *PSHFILEOPSTRUCTW;
typedef TASKDIALOGCONFIG *PTASKDIALOGCONFIG;
typedef INITCOMMONCONTROLSEX *PINITCOMMONCONTROLSEX;
typedef WINTRUST_DATA *PWINTRUST_DATA;
typedef WINTRUST_FILE_INFO *PWINTRUST_FILE_INFO;
typedef CERT_INFO *PCERT_INFO;
typedef SECURITY_ATTRIBUTES *PSECURITY_ATTRIBUTES;
typedef IMAGE_THUNK_DATA *PIMAGE_THUNK_DATA_;

struct HEADERITEM
{
    UINT mask;
    POINT pt;
    UINT cxy;
    void *hbm;
    void *hSubMenu;
};

struct IMAGEINFO
{
    int cx;
    int cy;
    int xHotspot;
    int yHotspot;
    UINT unused;
    HBITMAP hbmImage;
    HBITMAP hbmMask;
};

struct LVHITTESTINFO
{
    POINT pt;
    int iItem;
    int iSubItem;
    int flags;
};

typedef SECURITY_DESCRIPTOR *LPSECURITY_DESCRIPTOR;
typedef ULONG *LPULONG;
typedef SIZE *PSIZE;
typedef FILETIME *LPFILETIME;
typedef HEADERITEM *LPHEADERITEM;
typedef IMAGEINFO *LPIMAGEINFO;
typedef LVHITTESTINFO *LPLVHITTESTINFO;
typedef MSG *LPMSG;
typedef GUID *PCGUID;
typedef const GUID *REFGUID;

typedef HANDLE *LPHANDLE;
typedef HKEY *PHKEY;
typedef RECT *LPRECT;
typedef const RECT *LPCRECT;
typedef POINT *LPPOINT;
typedef SIZE *LPSIZE_;
typedef const void *LPCVOID;
typedef DWORD *PDWORD;
typedef SYSTEMTIME *LPSYSTEMTIME;
typedef OVERLAPPED *LPOVERLAPPED;
typedef WINDOWPLACEMENT *LPWINDOWPLACEMENT;
typedef TVITEM *LPTVITEM;
typedef TBBUTTON *LPTBBUTTON;
typedef WIN32_FIND_DATAW *LPWIN32_FIND_DATAW;
typedef PROCESSENTRY32W *LPPROCESSENTRY32W;
typedef OSVERSIONINFOW *LPOSVERSIONINFOW;
typedef MONITORINFO *LPMONITORINFO;
typedef TEXTMETRICW *LPTEXTMETRICW;
typedef TEXTMETRIC *LPTEXTMETRIC;
typedef SYSTEM_INFO *LPSYSTEM_INFO;
typedef WIN32_FIND_STREAM_DATA *LPWIN32_FIND_STREAM_DATA;
typedef SCROLLINFO *PSCROLLINFO;
typedef MENUITEMINFO *PMENUITEMINFO;
typedef COMBOBOXINFO *PCOMBOBOXINFO;
typedef BITMAPINFO *LPBITMAPINFO;
typedef REBARBANDINFO *LPREBARBANDINFO;
typedef TOOLINFO *PTOOLINFO;
typedef TCITEM *PTCITEM;
typedef LVITEM *PLVITEM;
typedef LVGROUP *PLVGROUP;
typedef LV_COLUMN *PLVCOLUMN;
typedef LVITEMINDEX *PLVITEMINDEX;
typedef TPMPARAMS *PTPMPARAMS;
typedef TRACKMOUSEEVENT *PTRACKMOUSEEVENT;
typedef TCHITTESTINFO *PTCHITTESTINFO;
typedef WNDCLASS *PWNDCLASS;
typedef WNDCLASSEX *PWNDCLASSEX;
typedef FLASHWINFO *PFLASHWINFO;
typedef SHFILEOPSTRUCTW *PSHFILEOPSTRUCTW;
typedef TASKDIALOGCONFIG *PTASKDIALOGCONFIG;
typedef INITCOMMONCONTROLSEX *PINITCOMMONCONTROLSEX;
typedef WINTRUST_DATA *PWINTRUST_DATA;
typedef WINTRUST_FILE_INFO *PWINTRUST_FILE_INFO;
typedef CERT_INFO *PCERT_INFO;
typedef SECURITY_ATTRIBUTES *PSECURITY_ATTRIBUTES;
typedef IMAGE_THUNK_DATA *PIMAGE_THUNK_DATA_;

// ---------------------------------------------------------------------------
// Value idioms.
//
// These carry no Win32 semantics of their own: they pack and unpack values.
// They are defined so that the translation units get past them and reach the
// calls that actually matter.  The WM_* / GWL_* / MB_* style constants are
// deliberately NOT defined — see the header comment.
// ---------------------------------------------------------------------------

#define RGB(r, g, b) ((COLORREF)(((BYTE)(r)) | (((WORD)((BYTE)(g))) << 8) | (((WORD)((BYTE)(b))) << 16)))

#define MAKELONG(low, high) ((LONG)(((WORD)(low)) | (((DWORD)(high)) << 16)))

#define LOWORD(value) ((WORD)(((DWORD)(value)) & 0xFFFF))
#define HIWORD(value) ((WORD)((((DWORD)(value)) >> 16) & 0xFFFF))

#define MAKEWPARAM(low, high) ((WPARAM)(((WORD)(low)) | (((DWORD)(high)) << 16)))
#define MAKELPARAM(low, high) ((LPARAM)(((LONG)(low)) | (((LONG)(high)) << 16)))

#define GET_X_LPARAM(lparam) (static_cast<int>(static_cast<short>(LOWORD(lparam))))
#define GET_Y_LPARAM(lparam) (static_cast<int>(static_cast<short>(HIWORD(lparam))))

#define GET_WHEEL_DELTA_WPARAM(wparam) (static_cast<short>(HIWORD(wparam)))
#define GET_APPCOMMAND_LPARAM(lparam) (static_cast<short>(HIWORD(lparam)))

#define GET_R_VALUE(color) (static_cast<BYTE>(color & 0xFF))
#define GET_G_VALUE(color) (static_cast<BYTE>((color >> 8) & 0xFF))
#define GET_B_VALUE(color) (static_cast<BYTE>((color >> 16) & 0xFF))

#define MAKEINTRESOURCEA(id) ((LPSTR)((ULONG_PTR)((WORD)(id))))
#define MAKEINTRESOURCEW(id) ((LPWSTR)((ULONG_PTR)((WORD)(id))))
#define MAKEINTRESOURCE(id) MAKEINTRESOURCEW(id)

#define MAKELANGID(primary, sub) ((WORD)(((BYTE)(primary)) | (((WORD)(sub)) << 8)))

#define ARRAYSIZE(array) (sizeof(array) / sizeof((array)[0]))

#ifndef UNREFERENCED_PARAMETER
#  define UNREFERENCED_PARAMETER(parameter) (void)(parameter)
#endif

#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define HRESULT_FROM_WIN32(error) ((HRESULT)(error))

#define INVALID_HANDLE_VALUE ((HANDLE)(LONG_PTR)-1)
#define INVALID_FILE_ATTRIBUTES ((DWORD)0xFFFFFFFF)

#define INDEXTOSTATEIMAGEMASK(state) (((state) & 0xFFFF0000) >> 16)

#define GET_KEYSTATE_WPARAM(wparam) ((wparam) & 0xFFFF)

#define POINTSTOPOINT(point, p)                                                     \
    do                                                                              \
    {                                                                               \
        (p).x = (point).x;                                                           \
        (p).y = (point).y;                                                           \
    } while (0)

// ---------------------------------------------------------------------------
// The Win32 API surface that Notepad++ actually calls.
//
// Every entry below was found by grepping PowerEditor/src for the call sites
// (see port/tools/win32-burndown.sh); nothing here is guessed.  Each one is
// marked with the "npp-port:" error attribute, so that a call fails to compile
// with a message that says exactly which API is missing.
// ---------------------------------------------------------------------------

// --- kernel32 -------------------------------------------------------------

NPP_PORT_DECL(BOOL, CompareFileTime, (const FILETIME *lpFileTime1, const FILETIME *lpFileTime2));
NPP_PORT_DECL(BOOL, CopyFileW, (LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, BOOL bFailIfExists));
NPP_PORT_DECL(BOOL, CopyFileExW, (LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, DWORD dwCopyFlags, LPBOOL lpCancel, LPVOID lpProgressRoutine, LPVOID lpData));
NPP_PORT_DECL(BOOL, CreateDirectoryW, (LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes));
NPP_PORT_DECL(HANDLE, CreateEventW, (LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCWSTR lpName));
NPP_PORT_DECL(HANDLE, CreateFileW, (LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile));
NPP_PORT_DECL(HANDLE, CreateFileMappingW, (HANDLE hFile, DWORD dwProtectFromCreate, DWORD dwDesiredAccess, LPCWSTR lpName, DWORD dwMaximumSizeHigh, DWORD dwMaximumSizeLow, LPVOID lpFileMappingAttributes));
NPP_PORT_DECL(HANDLE, CreateToolhelp32Snapshot, (DWORD dwFlags, DWORD th32ProcessID));
NPP_PORT_DECL(HANDLE, CreateThread, (LPSECURITY_ATTRIBUTES lpThreadAttributes, SIZE_T dwStackSize, LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter, DWORD dwCreationFlags, LPDWORD lpThreadId));
NPP_PORT_DECL(BOOL, DeleteFileW, (LPCWSTR lpFileName));
NPP_PORT_DECL(BOOL, DuplicateHandle, (HANDLE hSourceProcessHandle, HANDLE hSourceHandle, HANDLE hTargetProcessHandle, LPHANDLE lpTargetHandle, DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwOptions));
NPP_PORT_DECL(DWORD, ExpandEnvironmentStringsW, (LPCWSTR lpSrc, LPWSTR lpDst, DWORD dwSize));
NPP_PORT_DECL(BOOL, FileTimeToSystemTime, (const FILETIME *lpFileTime, LPSYSTEMTIME lpSystemTime));
NPP_PORT_DECL(BOOL, FindClose, (HANDLE hFindFile));
NPP_PORT_DECL(HANDLE, FindFirstFileW, (LPCWSTR lpFileName, LPWIN32_FIND_DATAW lpFindData));
NPP_PORT_DECL(BOOL, FindNextFileW, (HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindData));
NPP_PORT_DECL(HANDLE, FindFirstStreamW, (LPCWSTR lpFileName, DWORD dwSearchMode, WIN32_FIND_STREAM_DATA *lpStreamData));
NPP_PORT_DECL(BOOL, FlushFileBuffers, (HANDLE hFile));
NPP_PORT_DECL(DWORD, FormatMessageW, (DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId, LPWSTR lpBuffer, DWORD nSize, void *lpArguments));
NPP_PORT_DECL(DWORD, GetCurrentDirectoryW, (DWORD nBufferLength, LPWSTR lpBuffer));
NPP_PORT_DECL(HANDLE, GetCurrentProcess, (void));
NPP_PORT_DECL(DWORD, GetCurrentProcessId, (void));
NPP_PORT_DECL(DWORD, GetCurrentThreadId, (void));
NPP_PORT_DECL(int, GetDateFormatEx, (LPCWSTR lpLocale, DWORD dwFlags, const SYSTEMTIME *lpDate, LPCWSTR lpFormat, LPWSTR lpDateStr, int cchDate));
NPP_PORT_DECL(BOOL, GetDiskFreeSpaceExW, (LPCWSTR lpDirectoryName, ULARGE_INTEGER *lpFreeBytesAvailableToCaller, ULARGE_INTEGER *lpTotalNumberOfBytes, ULARGE_INTEGER *lpTotalNumberOfFreeBytes));
NPP_PORT_DECL(DWORD, GetFileAttributesW, (LPCWSTR lpFileName));
NPP_PORT_DECL(BOOL, GetFileAttributesExW, (LPCWSTR lpFileName, int iInfoLevelId, LPVOID lpFileInformation));
NPP_PORT_DECL(DWORD, GetFileVersionInfoSizeW, (LPCWSTR lpFilename, LPDWORD lpdwHandle));
NPP_PORT_DECL(BOOL, GetFileVersionInfoW, (LPCWSTR lpFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData));
NPP_PORT_DECL(DWORD, GetFullPathNameW, (LPCWSTR lpFileName, DWORD nBufferLength, LPWSTR lpBuffer, LPWSTR lpFilePart));
NPP_PORT_DECL(DWORD, GetLongPathNameW, (LPCWSTR lpShortPath, LPWSTR lpLongPath, DWORD cchBuffer));
NPP_PORT_DECL(DWORD, GetModuleFileNameW, (HMODULE hModule, LPWSTR lpFilename, DWORD nSize));
NPP_PORT_DECL(HMODULE, GetModuleHandleW, (LPCWSTR lpModuleName));
NPP_PORT_DECL(FARPROC, GetProcAddress, (HMODULE hModule, LPCSTR lpProcName));
NPP_PORT_DECL(BOOL, GetSystemInfo, (LPSYSTEM_INFO lpSystemInfo));
NPP_PORT_DECL(DWORD, GetTempPathW, (DWORD nBufferLength, LPWSTR lpBuffer));
NPP_PORT_DECL(unsigned long long, GetTickCount64, (void));
NPP_PORT_DECL(int, GetTimeFormatEx, (LPCWSTR lpLocale, DWORD dwFlags, const SYSTEMTIME *lpTime, LPCWSTR lpFormat, LPWSTR lpTimeStr, int cchTime));
NPP_PORT_DECL(BOOL, GetVersionExW, (LPOSVERSIONINFOW lpVersionInfo));
NPP_PORT_DECL(HGLOBAL, GlobalAlloc, (UINT uFlags, SIZE_T dwBytes));
NPP_PORT_DECL(HGLOBAL, GlobalFree, (HGLOBAL hMem));
NPP_PORT_DECL(LPVOID, GlobalLock, (HGLOBAL hMem));
NPP_PORT_DECL(BOOL, GlobalUnlock, (HGLOBAL hMem));
NPP_PORT_DECL(SIZE_T, GlobalSize, (HGLOBAL hMem));
NPP_PORT_DECL(HLOCAL, LocalAlloc, (UINT uFlags, SIZE_T uBytes));
NPP_PORT_DECL(HLOCAL, LocalFree, (HLOCAL hMem));
NPP_PORT_DECL(LPVOID, MapViewOfFile, (HANDLE hFile, DWORD dwDesiredAccess, DWORD dwFileOffsetHigh, DWORD dwFileOffsetLow, SIZE_T dwNumberOfBytesToMap));
NPP_PORT_DECL(HANDLE, OpenFileMappingW, (DWORD dwDesiredAccess, BOOL bInheritHandle, LPCWSTR lpName));
NPP_PORT_DECL(HANDLE, OpenProcess, (DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwProcessId));
NPP_PORT_DECL(BOOL, Process32FirstW, (HANDLE hSnapshot, LPPROCESSENTRY32W lppe));
NPP_PORT_DECL(BOOL, Process32NextW, (HANDLE hSnapshot, LPPROCESSENTRY32W lppe));
NPP_PORT_DECL(BOOL, QueryFullProcessImageNameW, (HANDLE hProcess, DWORD dwFlags, LPWSTR lpExeName, PDWORD lpdwSize));
NPP_PORT_DECL(BOOL, ReadDirectoryChangesW, (HANDLE hDirectory, void *lpBuffer, DWORD nBufferLength, BOOL bWatchSubtree, DWORD dwNotifyFilter, void *lpBytesReturned, DWORD *lpCompletionBytes, BOOL fOverlapped, void *lpCompletionRoutine));
NPP_PORT_DECL(BOOL, ReadFile, (HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPOVERLAPPED lpOverlapped));
NPP_PORT_DECL(BOOL, ReplaceFileW, (LPCWSTR lpReplacedFileName, LPCWSTR lpReplacementFileName, LPCWSTR lpBackupFileName, DWORD dwReplaceFlags, LPVOID lpExclude, LPVOID lpReserved));
NPP_PORT_DECL(BOOL, SetCurrentDirectoryW, (LPCWSTR lpPathName));
NPP_PORT_DECL(BOOL, SetEndOfFile, (HANDLE hFile));
NPP_PORT_DECL(BOOL, SetFileAttributesW, (LPCWSTR lpFileName, DWORD dwFileAttributes));
NPP_PORT_DECL(BOOL, SetFilePointerEx, (HANDLE hFile, LARGE_INTEGER *liDistanceToMove, LARGE_INTEGER *lpNewFilePointer, DWORD dwMoveMethod));
NPP_PORT_DECL(BOOL, SetFileTime, (HANDLE hFile, const FILETIME *lpCreationTime, const FILETIME *lpLastAccessTime, const FILETIME *lpLastWriteTime));
NPP_PORT_DECL_VOID(SetLastError, (DWORD dwErrCode));
NPP_PORT_DECL_VOID(Sleep, (DWORD dwMilliseconds));
NPP_PORT_DECL(BOOL, TerminateThread, (HANDLE hThread, UINT uExitCode));
NPP_PORT_DECL(BOOL, VirtualProtect, (LPVOID lpAddress, SIZE_T dwSize, DWORD flNewProtect, PDWORD lpflOldProtect));
NPP_PORT_DECL(DWORD, WaitForSingleObject, (HANDLE hHandle, DWORD dwMilliseconds));
NPP_PORT_DECL(BOOL, WaitForSingleObjectEx, (HANDLE hHandle, DWORD dwMilliseconds, BOOL bWaitAlertable));
NPP_PORT_DECL(BOOL, WriteFile, (HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPOVERLAPPED lpOverlapped));
NPP_PORT_DECL(BOOL, MoveFileExW, (LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, DWORD dwFlags));
NPP_PORT_DECL(BOOL, SystemTimeToTzSpecificLocalTime, (const SYSTEMTIME *lpUniversalTime, const void *lpTimeZoneInformation, LPSYSTEMTIME lpLocalTime));
NPP_PORT_DECL(BOOL, QueueUserAPC, (APC lpfnAPC, HANDLE hThread, DWORD dwData));
NPP_PORT_DECL_VOID(RtlGetNtVersionNumbers, (LPDWORD lpVersion, LPDWORD lpBuild, LPDWORD lpType));
NPP_PORT_DECL(BOOL, IsTextUnicode, (const WCHAR *lpszText));

// --- advapi32: registry ----------------------------------------------------

NPP_PORT_DECL(long, RegCloseKey, (HKEY hKey));
NPP_PORT_DECL(long, RegCreateKeyExW, (HKEY hKey, LPCWSTR lpSubKey, DWORD Reserved, LPWSTR lpClass, DWORD dwOptions, DWORD samDesired, PHKEY phkResult));
NPP_PORT_DECL(long, RegDeleteKey, (HKEY hKey, LPCSTR lpSubKey));
NPP_PORT_DECL(long, RegDeleteValueW, (HKEY hKey, LPCWSTR lpValueName));
NPP_PORT_DECL(long, RegEnumKeyExW, (HKEY hKey, DWORD dwIndex, LPWSTR lpName, LPDWORD lpcchName, LPWSTR lpClass, LPDWORD lpcchClass, LPDWORD lpftLastWriteTime));
NPP_PORT_DECL(long, RegGetValueW, (HKEY hKey, LPCWSTR lpSubKey, DWORD dwReserved, LPVOID pvData, LPDWORD pcbData, LPDWORD pType));
NPP_PORT_DECL(long, RegOpenKeyExA, (HKEY hKey, LPCSTR lpSubKey, DWORD ulOptions, PHKEY phkResult));
NPP_PORT_DECL(long, RegOpenKeyExW, (HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions, PHKEY phkResult));
NPP_PORT_DECL(long, RegQueryInfoKeyW, (HKEY hKey, LPWSTR lpClass, LPDWORD lpcchClass, LPDWORD lpcchReserved, LPDWORD lpcchSubKeys, LPDWORD lpcchMaxSubKeyLen, LPDWORD lpcchMaxClassLen, LPDWORD lpftLastWriteTime));
NPP_PORT_DECL(long, RegQueryValueExA, (HKEY hKey, LPCSTR lpValueName, LPDWORD lpdwReserved, LPDWORD lpdwType, LPBYTE lpData, LPDWORD lpcbData));
NPP_PORT_DECL(long, RegQueryValueExW, (HKEY hKey, LPCWSTR lpValueName, LPDWORD lpdwReserved, LPDWORD lpdwType, LPBYTE lpData, LPDWORD lpcbData));
NPP_PORT_DECL(long, RegSetValueExW, (HKEY hKey, LPCWSTR lpValueName, DWORD Reserved, DWORD dwType, const BYTE *lpData, DWORD cbData));
NPP_PORT_DECL(BOOL, VerQueryValueW, (HKEY hKey, LPCWSTR lpSubKey, LPVOID *lpValue, LPDWORD lpcbValue));


// --- user32 ----------------------------------------------------------------

NPP_PORT_DECL(BOOL, AppendMenuW, (HMENU hMenu, UINT uFlags, UINT_PTR uIDNewItem, LPCWSTR lpString));
NPP_PORT_DECL(LRESULT, CallNextHookEx, (HHOOK hhk, int nCode, WPARAM wParam, LPARAM lParam));
NPP_PORT_DECL(BOOL, CheckMenuItem, (HMENU hMenu, UINT uIDCheckItem, UINT uCheck));
NPP_PORT_DECL(BOOL, CheckMenuRadioItem, (HMENU hMenu, UINT uIDCheckItem, UINT uIDFirstItem, UINT uIDLastItem, UINT uCheck));
NPP_PORT_DECL(HWND, ChildWindowFromPointEx, (HWND hwndParent, POINT pt, UINT uFlags));
NPP_PORT_DECL(HACCEL, CreateAcceleratorTable, (const ACCEL *lpaccel, int cAccel));
NPP_PORT_DECL(HWND, CreateDialogIndirectParamW, (HINSTANCE hInstance, const DLGTEMPLATE *lpTemplate, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM lParam));
NPP_PORT_DECL(HWND, CreateDialogParamW, (HINSTANCE hInstance, LPCWSTR lpTemplateName, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM lParam));
NPP_PORT_DECL(HWND, CreateWindowExW, (DWORD dwExStyle, LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam));
NPP_PORT_DECL(HWND, CreateWindowExA, (DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam));
NPP_PORT_DECL(HWND, CreateWindowEx, (DWORD dwExStyle, LPCTSTR lpClassName, LPCTSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam));
NPP_PORT_DECL(HWND, CreateWindowW, (LPCWSTR lpClassName, LPCWSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam));
NPP_PORT_DECL(LRESULT, DefWindowProc, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam));
NPP_PORT_DECL(BOOL, DestroyAcceleratorTable, (HACCEL hAccel));
NPP_PORT_DECL(BOOL, DestroyMenu, (HMENU hMenu));
NPP_PORT_DECL(BOOL, DestroyWindow, (HWND hWnd));
NPP_PORT_DECL(LRESULT, DispatchMessageW, (const MSG *lpMsg));
NPP_PORT_DECL(BOOL, DrawEdge, (HDC hdc, const RECT *lpRect, RECT *lpRectEdge, UINT uEdge, UINT uFlags));
NPP_PORT_DECL(BOOL, DrawFocusRect, (HDC hdc, const RECT *lpRect));
NPP_PORT_DECL(BOOL, DrawFrameControl, (HDC hdc, const RECT *lpRect, UINT uType, UINT uState));
NPP_PORT_DECL(BOOL, DrawMenuBar, (HDC hdc, RECT *lpRect));
NPP_PORT_DECL(int, DrawTextW, (HDC hdc, LPCWSTR lpchText, int cchText, RECT *lprc, UINT uFormat));
NPP_PORT_DECL(int, DrawTextExW, (HDC hdc, LPCWSTR lpchText, int cchText, RECT *lprc, UINT uFormat, void *lpDrawTextParams));
NPP_PORT_DECL(BOOL, EnableMenuItem, (HMENU hMenu, UINT uIDEnableItem, UINT uEnable));
NPP_PORT_DECL(BOOL, EnableWindow, (HWND hWnd, BOOL bEnable));
NPP_PORT_DECL(BOOL, EndDialog, (HWND hWndDialog, INT_PTR nResult));
NPP_PORT_DECL(BOOL, EnumChildWindows, (HWND hWndParent, ENUMPROC lpEnumFunc, LPARAM lParam));
NPP_PORT_DECL(BOOL, EnumDisplayMonitors, (HDC hdc, LPCRECT lprcClip, void *lpEnumFunc, LPARAM dwData));
NPP_PORT_DECL(int, EnumFontFamiliesExW, (HDC hdc, const LOGFONTW *lpLogfont, FONTENUMPROCW lpProc, LPARAM lParam, DWORD dwFlags));
NPP_PORT_DECL(BOOL, EnumThreadWindows, (DWORD dwThreadId, ENUMPROC lpfn, LPARAM lParam));
NPP_PORT_DECL(BOOL, EqualRect, (const RECT *lpRect1, const RECT *lpRect2));
NPP_PORT_DECL(int, FillRect, (HDC hdc, const RECT *lpRect, HBRUSH hbr));
NPP_PORT_DECL(HWND, FindWindowW, (LPCWSTR lpClassName, LPCWSTR lpWindowName));
NPP_PORT_DECL(HWND, FindWindowExW, (HWND hWndParent, HWND hWndChildAfter, LPCWSTR lpszClass, LPCWSTR lpszWindow));
NPP_PORT_DECL(BOOL, FlashWindowEx, (FLASHWINFO *lpfwi));
NPP_PORT_DECL(HWND, GetActiveWindow, (void));
NPP_PORT_DECL(HWND, GetAncestor, (HWND hwnd, GA_FLAGS gaFlags));
NPP_PORT_DECL(HWND, GetCapture, (void));
NPP_PORT_DECL(int, GetClassNameA, (HWND hWnd, LPSTR lpClassName, int nMaxCount));
NPP_PORT_DECL(int, GetClassNameW, (HWND hWnd, LPWSTR lpClassName, int nMaxCount));
NPP_PORT_DECL(BOOL, GetClientRect, (HWND hWnd, LPRECT lpRect));
NPP_PORT_DECL(HANDLE, GetClipboardData, (UINT uClipboardFormat));
NPP_PORT_DECL(BOOL, GetComboBoxInfo, (HWND hwnd, PCOMBOBOXINFO pcbi));
NPP_PORT_DECL(BOOL, GetCursorPos, (LPPOINT lpPoint));
NPP_PORT_DECL(HDC, GetDC, (HWND hWnd));
NPP_PORT_DECL(HDC, GetDCEx, (HWND hWnd, HDC *phdc, RECT *prcClip, UINT flags));
NPP_PORT_DECL(int, GetDlgCtrlID, (HWND hWnd));
NPP_PORT_DECL(HWND, GetDlgItem, (HWND hDlg, int nIDDlgItem));
NPP_PORT_DECL(UINT, GetDlgItemInt, (HWND hDlg, int nIDDlgItem, LPBOOL lpTranslated, BOOL bSigned));
NPP_PORT_DECL(int, GetDlgItemTextA, (HWND hDlg, int nIDDlgItem, LPSTR lpString, int nMaxCount));
NPP_PORT_DECL(int, GetDlgItemTextW, (HWND hDlg, int nIDDlgItem, LPWSTR lpString, int nMaxCount));
NPP_PORT_DECL(HWND, GetFocus, (void));
NPP_PORT_DECL(BOOL, GetKeyboardState, (PBYTE lpKeyState));
NPP_PORT_DECL(short, GetKeyState, (int nVirtKey));
NPP_PORT_DECL(HWND, GetLastActivePopup, (HWND hWnd));
NPP_PORT_DECL(DWORD, GetLastError, (void));
NPP_PORT_DECL(HMENU, GetMenu, (HWND hWnd));
NPP_PORT_DECL(BOOL, GetMenuBarInfo, (HWND hWnd, long lMenuBarID, PMENUITEMINFO pmbi));
NPP_PORT_DECL(int, GetMenuItemCount, (HMENU hMenu));
NPP_PORT_DECL(UINT, GetMenuItemID, (HMENU hMenu, int nPos));
NPP_PORT_DECL(BOOL, GetMenuItemInfoW, (HMENU hMenu, UINT uItem, BOOL bGetByPosition, PMENUITEMINFO lpItemInfo));
NPP_PORT_DECL(UINT, GetMenuState, (HMENU hMenu, UINT uId, UINT uFlags));
NPP_PORT_DECL(int, GetMenuStringW, (HMENU hMenu, UINT uIDItem, LPWSTR lpString, int cchMax, UINT uFlag));
NPP_PORT_DECL(BOOL, GetMessageW, (LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax));
NPP_PORT_DECL(BOOL, GetMonitorInfoW, (HMONITOR hMonitor, LPMONITORINFO lpmi));
NPP_PORT_DECL(HWND, GetParent, (HWND hWnd));
NPP_PORT_DECL(BOOL, GetScrollInfo, (HWND hwnd, UINT idBar, PSCROLLINFO lpsi));
NPP_PORT_DECL(HMENU, GetSubMenu, (HMENU hMenu, int nPos));
NPP_PORT_DECL(HBRUSH, GetSysColorBrush, (int nIndex));
NPP_PORT_DECL(DWORD, GetSysColor, (int nIndex));
NPP_PORT_DECL(int, GetSystemMetrics, (int nIndex));
NPP_PORT_DECL(HWND, GetWindow, (HWND hWnd, UINT uCmd));
NPP_PORT_DECL(HDC, GetWindowDC, (HWND hWnd));
NPP_PORT_DECL(long, GetWindowLongW, (HWND hWnd, int nIndex));
NPP_PORT_DECL(LONG_PTR, GetWindowLongPtrW, (HWND hWnd, int nIndex));
NPP_PORT_DECL(LONG_PTR, GetWindowLongPtr, (HWND hWnd, int nIndex));
NPP_PORT_DECL(BOOL, GetWindowPlacement, (HWND hWnd, LPWINDOWPLACEMENT lpwndpl));
NPP_PORT_DECL(BOOL, GetWindowRect, (HWND hWnd, LPRECT lpRect));
NPP_PORT_DECL(int, GetWindowTextA, (HWND hWnd, LPSTR lpString, int nMaxCount));
NPP_PORT_DECL(int, GetWindowTextW, (HWND hWnd, LPWSTR lpString, int nMaxCount));
NPP_PORT_DECL(int, GetWindowTextLengthW, (HWND hWnd));
NPP_PORT_DECL(DWORD, GetWindowThreadProcessId, (HWND hWnd, LPDWORD lpdwProcessId));
NPP_PORT_DECL(BOOL, HideCaret, (HWND hWnd));
NPP_PORT_DECL(BOOL, InsertMenuW, (HMENU hMenu, UINT uPosition, UINT uFlags, LPCWSTR lpString));
NPP_PORT_DECL(BOOL, InsertMenuItemW, (HMENU hMenu, UINT uItem, BOOL bByPosition, const MENUITEMINFO *lpmii));
NPP_PORT_DECL(int, IntersectClipRect, (HDC hdc, int x1, int y1, int x2, int y2));
NPP_PORT_DECL(BOOL, InvalidateRect, (HWND hWnd, const RECT *lpRect, BOOL bErase));
NPP_PORT_DECL(BOOL, IsChild, (HWND hWndParent, HWND hWnd));
NPP_PORT_DECL(BOOL, IsClipboardFormatAvailable, (UINT format));
NPP_PORT_DECL(BOOL, IsDialogMessageW, (HWND hwndDlg, LPMSG lpMsg));
NPP_PORT_DECL(BOOL, IsIconic, (HWND hWnd));
NPP_PORT_DECL(BOOL, IsWindow, (HWND hWnd));
NPP_PORT_DECL(BOOL, IsWindowEnabled, (HWND hWnd));
NPP_PORT_DECL(BOOL, IsWindowVisible, (HWND hWnd));
NPP_PORT_DECL(BOOL, IsZoomed, (HWND hWnd));
NPP_PORT_DECL(BOOL, KillTimer, (HWND hWnd, UINT_PTR uTimerID));
NPP_PORT_DECL(BOOL, LockWindowUpdate, (HWND hWnd));
NPP_PORT_DECL(int, MapWindowPoints, (HWND hWndSrc, HWND hWndDest, POINT *lpPoints, UINT uCount));
NPP_PORT_DECL(BOOL, MessageBeep, (UINT uType));
NPP_PORT_DECL(int, MessageBoxA, (HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType));
NPP_PORT_DECL(int, MessageBoxW, (HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType));
NPP_PORT_DECL(BOOL, ModifyMenuW, (HMENU hMenu, UINT uPosition, UINT uModify, LPCWSTR lpString));
NPP_PORT_DECL(HMONITOR, MonitorFromPoint, (POINT pt, DWORD dwFlags));
NPP_PORT_DECL(HMONITOR, MonitorFromRect, (const RECT *lprc, DWORD dwFlags));
NPP_PORT_DECL(HMONITOR, MonitorFromWindow, (HWND hwnd, DWORD dwFlags));
NPP_PORT_DECL(BOOL, MoveWindow, (HWND hWnd, int X, int Y, int nWidth, int nHeight, BOOL bRepaint));
NPP_PORT_DECL(BOOL, OffsetRect, (LPRECT lpRect, int dx, int dy));
NPP_PORT_DECL(BOOL, OpenClipboard, (HWND hWndNewOwner));
NPP_PORT_DECL(BOOL, PeekMessageW, (LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg));
NPP_PORT_DECL(BOOL, PostMessageW, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam));
NPP_PORT_DECL_VOID(PostQuitMessage, (int nExitCode));
NPP_PORT_DECL(BOOL, PtInRect, (const RECT *lprc, POINT pt));
NPP_PORT_DECL(BOOL, RectVisible, (const RECT *lprc));
NPP_PORT_DECL(BOOL, RedrawWindow, (HWND hWnd, const RECT *lprcUpdate, HRGN hrgnUpdate, UINT flags));
NPP_PORT_DECL(UINT, RegisterClipboardFormatW, (LPCWSTR lpszFormat));
NPP_PORT_DECL(ATOM, RegisterClassW, (const WNDCLASS *lpWndClass));
NPP_PORT_DECL(ATOM, RegisterClassExW, (const WNDCLASSEX *lpwcx));
NPP_PORT_DECL(UINT, RegisterWindowMessageW, (LPCWSTR lpString));
NPP_PORT_DECL(BOOL, ReleaseCapture, (void));
NPP_PORT_DECL(int, ReleaseDC, (HWND hWnd, HDC hDC));
NPP_PORT_DECL(BOOL, RemoveMenu, (HMENU hMenu, UINT uPosition));
NPP_PORT_DECL(LRESULT, SendDlgItemMessageW, (HWND hDlg, int nIDDlgItem, UINT uMsg, WPARAM wParam, LPARAM lParam));
NPP_PORT_DECL(LRESULT, SendMessageW, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam));
NPP_PORT_DECL(LRESULT, SendMessageTimeoutW, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, UINT fuFlags, UINT uTimeout, PDWORD_PTR lpdwResult));
NPP_PORT_DECL(HWND, SetCapture, (HWND hWnd));
NPP_PORT_DECL(BOOL, SetCaretPos, (int x, int y));
NPP_PORT_DECL(HANDLE, SetClipboardData, (UINT uClipboardFormat, HANDLE hMem));
NPP_PORT_DECL(BOOL, SetDlgItemInt, (HWND hDlg, int nIDDlgItem, UINT uValue, BOOL bSigned));
NPP_PORT_DECL(BOOL, SetDlgItemTextA, (HWND hDlg, int nIDDlgItem, LPCSTR lpString));
NPP_PORT_DECL(BOOL, SetDlgItemTextW, (HWND hDlg, int nIDDlgItem, LPCWSTR lpString));
NPP_PORT_DECL(HWND, SetFocus, (HWND hWnd));
NPP_PORT_DECL(BOOL, SetForegroundWindow, (HWND hWnd));
NPP_PORT_DECL(BOOL, SetMenu, (HWND hWnd, HMENU hMenu));
NPP_PORT_DECL(BOOL, SetMenuItemBitmaps, (HMENU hMenu, UINT uIDItem, HBITMAP hbmChecked, HBITMAP hbmUnchecked));
NPP_PORT_DECL(BOOL, SetMenuItemInfoW, (HMENU hMenu, UINT uItem, BOOL bByPosition, const MENUITEMINFO *lpmii));
NPP_PORT_DECL(HWND, SetParent, (HWND hWndChild, HWND hWndNewParent));
NPP_PORT_DECL(HANDLE, SetPropW, (HWND hWnd, LPCWSTR lpString, HANDLE hData));
NPP_PORT_DECL(BOOL, SetRectEmpty, (LPRECT lpRect));
NPP_PORT_DECL(int, SetScrollInfo, (HWND hwnd, int idBar, const SCROLLINFO *lpsi, BOOL fRedraw));
NPP_PORT_DECL(int, SetScrollPos, (HWND hWnd, int nPos));
NPP_PORT_DECL(int, SetScrollRange, (HWND hWnd, int nBar, int nMinPos, int nMaxPos));
NPP_PORT_DECL(UINT_PTR, SetTimer, (HWND hWnd, UINT_PTR nIDEvent, UINT uElapse, void *lpTimerFunc));
NPP_PORT_DECL(LONG_PTR, SetWindowLongPtrW, (HWND hWnd, int nIndex, LONG_PTR dwNewLong));
NPP_PORT_DECL(BOOL, SetWindowPlacement, (HWND hWnd, const WINDOWPLACEMENT *lpwndpl));
NPP_PORT_DECL(BOOL, SetWindowPos, (HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags));
NPP_PORT_DECL(BOOL, SetWindowTextW, (HWND hWnd, LPCWSTR lpString));
NPP_PORT_DECL(HHOOK, SetWindowsHookExW, (int idHook, HOOKPROC lpfn, HMODULE hMod, DWORD dwThreadId));
NPP_PORT_DECL(BOOL, ShowCaret, (HWND hWnd));
NPP_PORT_DECL(int, ShowCursor, (int bShow));
NPP_PORT_DECL(BOOL, ShowScrollBar, (HWND hWnd, int nBar));
NPP_PORT_DECL(BOOL, ShowWindow, (HWND hWnd, int nCmdShow));
NPP_PORT_DECL(BOOL, SystemParametersInfoW, (UINT uiParam, UINT uiParam2, PVOID pvParam, UINT fWinIni));
NPP_PORT_DECL(int, ToAscii, (UINT uVirtualKey, UINT uScanCode, const BYTE *lpKeyState, LPBYTE lpAscii, LPWSTR lpUnicode));
NPP_PORT_DECL(BOOL, TrackMouseEvent, (TRACKMOUSEEVENT *lpTrackEvent));
NPP_PORT_DECL(BOOL, TrackPopupMenu, (HMENU hMenu, UINT uFlags, int x, int y, int nReserved, HWND hWnd, const RECT *lptRect));
NPP_PORT_DECL(BOOL, TrackPopupMenuEx, (HMENU hMenu, UINT uFlags, int x, int y, int nReserved, HWND hWnd, const RECT *lptRect, UINT uExStyle));
NPP_PORT_DECL(BOOL, TranslateAcceleratorW, (HWND hWnd, HACCEL hAccel, LPMSG lpMsg));
NPP_PORT_DECL(BOOL, TranslateMessage, (const MSG *lpMsg));
NPP_PORT_DECL(BOOL, UnhookWindowsHookEx, (HHOOK hhk));
NPP_PORT_DECL(BOOL, UnregisterClassW, (LPCWSTR lpClassName, HINSTANCE hInstance));
NPP_PORT_DECL(BOOL, UpdateWindow, (HWND hWnd));
NPP_PORT_DECL(HWND, WindowFromPoint, (POINT Point));
NPP_PORT_DECL(HRESULT, SetWindowTheme, (HWND hWnd, LPCWSTR pszSubAppName, LPCWSTR pszDefaultTheme));
NPP_PORT_DECL(BOOL, SetLayeredWindowAttributes, (HWND hWnd, COLORREF crKey, BYTE bAlpha, DWORD dwFlags));
NPP_PORT_DECL(HRESULT, EnableThemeDialogTexture, (HWND hWnd, LPCWSTR pszSubAppName, LPCWSTR pszDefaultTheme));
NPP_PORT_DECL(BOOL, AddClipboardFormatListener, (HWND hwnd));
NPP_PORT_DECL(BOOL, RemoveClipboardFormatListener, (HWND hwnd));


// --- gdi32 -----------------------------------------------------------------

NPP_PORT_DECL(BOOL, AlphaBlend, (HDC hdcDest, int xDest, int yDest, int cxDest, int cyDest, HDC hdcSrc, int xSrc, int ySrc, int cxSrc, int cySrc, BLENDFUNCTION blendFunction));
NPP_PORT_DECL(BOOL, BitBlt, (HDC hdcDest, int nXDest, int nYDest, int nWidth, int nHeight, HDC hdcSrc, int nXSrc, int nYSrc, DWORD dwRop));
NPP_PORT_DECL(BOOL, ColorAdjustLuma, (const RGBQUAD *rgbQuad, int lValue, double fScale));
NPP_PORT_DECL(HBITMAP, CreateBitmap, (int nWidth, int nHeight, int nPlanes, int nBitsPerPixel, const void *lpBits));
NPP_PORT_DECL(HBITMAP, CreateCompatibleBitmap, (HDC hdc, int cx, int cy));
NPP_PORT_DECL(HDC, CreateCompatibleDC, (HDC hdc));
NPP_PORT_DECL(HBITMAP, CreateDIBSection, (HDC hdc, const BITMAPINFO *pbmi, UINT iUsage, void **ppvBits, HANDLE hSection, DWORD dwOffset));
NPP_PORT_DECL(HFONT, CreateFont, (int nHeight, int nWidth, int nEscapement, int nOrientation, int nWeight, DWORD fdwItalic, DWORD fdwUnderline, DWORD fdwStrikeOut, DWORD fdwCharSet, DWORD fdwOutputPrecision, DWORD fdwClipPrecision, DWORD fdwQuality, DWORD fdwPitchAndFamily, LPCWSTR lpszFace));
NPP_PORT_DECL(HFONT, CreateFontIndirectW, (const LOGFONTW *lplf));
NPP_PORT_DECL(HBRUSH, CreateHatchBrush, (int iStyle, COLORREF crColor));
NPP_PORT_DECL(HBRUSH, CreatePatternBrush, (HBITMAP hBitmap));
NPP_PORT_DECL(HPEN, CreatePen, (int iStyle, int cWidth, COLORREF crColor));
NPP_PORT_DECL(HRGN, CreateRectRgn, (int left, int top, int right, int bottom));
NPP_PORT_DECL(HRGN, CreateRectRgnIndirect, (const RECT *lprc));
NPP_PORT_DECL(HBRUSH, CreateSolidBrush, (COLORREF crColor));
NPP_PORT_DECL(BOOL, DeleteDC, (HDC hdc));
NPP_PORT_DECL(BOOL, DeleteObject, (HGDIOBJ hObject));
NPP_PORT_DECL(HICON, CreateIconIndirect, (const ICONINFO *piconinfo));
NPP_PORT_DECL(BOOL, DestroyIcon, (HICON hIcon));
NPP_PORT_DECL(int, ExcludeClipRect, (HDC hdc, int left, int top, int right, int bottom));
NPP_PORT_DECL(BOOL, ExtTextOutW, (HDC hdc, int x, int y, UINT options, const RECT *lpRect, LPCWSTR lpString, UINT c, const void *lpDx));
NPP_PORT_DECL(int, GetClipRgn, (HDC hdc, HRGN hrgn));
NPP_PORT_DECL(int, GetDIBits, (HDC hdc, HBITMAP hbmp, UINT uStartScan, UINT cScanLines, void *lpvBits, const BITMAPINFO *lpbmi, UINT uUsage));
NPP_PORT_DECL(int, GetDeviceCaps, (HDC hdc, int nIndex));
NPP_PORT_DECL(int, GetObjectW, (HGDIOBJ h, int cb, void *pv));
NPP_PORT_DECL(COLORREF, GetPixel, (HDC hdc, int x, int y));
NPP_PORT_DECL(int, GetROP2, (HDC hdc));
NPP_PORT_DECL(HGDIOBJ, GetStockObject, (int i));
NPP_PORT_DECL(BOOL, GetTextExtentPoint32W, (HDC hdc, LPCWSTR lpString, int cString, LPSIZE psiz));
NPP_PORT_DECL(BOOL, GetTextMetricsW, (HDC hdc, LPTEXTMETRICW lptm));
NPP_PORT_DECL(BOOL, IntersectRect, (LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2));
NPP_PORT_DECL(BOOL, LineTo, (HDC hdc, int x, int y));
NPP_PORT_DECL(BOOL, MoveToEx, (HDC hdc, int x, int y, void *lppt));
NPP_PORT_DECL(BOOL, PatBlt, (HDC hdc, int x, int y, int cx, int cy, DWORD rop));
NPP_PORT_DECL(BOOL, Polygon, (HDC hdc, const POINT *lpPoints, int nCount));
NPP_PORT_DECL(BOOL, Polyline, (HDC hdc, const POINT *lpPoints, int nCount));
NPP_PORT_DECL(BOOL, Rectangle, (HDC hdc, int left, int top, int right, int bottom));
NPP_PORT_DECL(BOOL, RoundRect, (HDC hdc, int left, int top, int right, int bottom, int width, int height));
NPP_PORT_DECL(int, SaveDC, (HDC hdc));
NPP_PORT_DECL(int, RestoreDC, (HDC hdc, int nSavedDC));
NPP_PORT_DECL(int, SelectClipRgn, (HDC hdc, HRGN hrgn));
NPP_PORT_DECL(HGDIOBJ, SelectObject, (HDC hdc, HGDIOBJ hObj));
NPP_PORT_DECL(int, SetBkMode, (HDC hdc, int iMode));
NPP_PORT_DECL(BOOL, SetBrushOrgEx, (HDC hdc, int x, int y, void *lppt));
NPP_PORT_DECL(COLORREF, SetDCBrushColor, (HDC hdc, COLORREF crColor));
NPP_PORT_DECL(COLORREF, SetDCPenColor, (HDC hdc, COLORREF crColor));
NPP_PORT_DECL(int, SetDIBits, (HDC hdc, HBITMAP hbm, UINT uStartScan, UINT cLines, const void *lpvBits, const BITMAPINFO *lpbmi, UINT Usage));
NPP_PORT_DECL(int, SetROP2, (HDC hdc, int iROP));
NPP_PORT_DECL(int, SetStretchBltMode, (HDC hdc, int iMode));
NPP_PORT_DECL(UINT, SetTextAlign, (HDC hdc, UINT f));
NPP_PORT_DECL(COLORREF, SetTextColor, (HDC hdc, COLORREF crColor));
NPP_PORT_DECL(int, StretchDIBits, (HDC hdcDest, int xDest, int yDest, int cxDest, int cyDest, int xSrc, int ySrc, int cxSrc, int cySrc, const void *lpvBits, const BITMAPINFO *lpbmi, UINT iUsage, DWORD dwRop));
NPP_PORT_DECL(BOOL, GetIconInfo, (HICON hIcon, PICONINFO piconinfo));
NPP_PORT_DECL(HBITMAP, LoadBitmapW, (HINSTANCE hInstance, LPCWSTR lpBitmapName));
NPP_PORT_DECL(HCURSOR, LoadCursorW, (HINSTANCE hInstance, LPCWSTR lpCursorName));
NPP_PORT_DECL(HICON, LoadIconW, (HINSTANCE hInstance, LPCWSTR lpIconName));
NPP_PORT_DECL(HICON, LoadIconWithScaleDown, (HINSTANCE hinst, LPCWSTR pszIconName, int cx, int cy));
NPP_PORT_DECL(HGDIOBJ, LoadImageW, (HINSTANCE hinst, LPCWSTR lpszName, HINSTANCE hinstLoad, UINT uType, int cxDesired, int cyDesired));
NPP_PORT_DECL(HRESULT, DwmGetColorizationColor, (HRESULT *pColorizationColor, DWORD dwFlags, BOOL *pfColorizationColor));
NPP_PORT_DECL(HRESULT, DwmSetWindowAttribute, (HWND hwnd, DWORD dwAttribute, LPCVOID pvAttribute, DWORD cbAttribute));


// --- comctl32 --------------------------------------------------------------

NPP_PORT_DECL(BOOL, InitCommonControls, (void));
NPP_PORT_DECL(BOOL, InitCommonControlsEx, (PINITCOMMONCONTROLSEX picce));
NPP_PORT_DECL(LRESULT, DefSubclassProc, (HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam));
NPP_PORT_DECL(BOOL, SetWindowSubclass, (HWND hWnd, SUBCLASSPROC pfnSubclass, UINT_PTR uIdSubclass, DWORD_PTR dwRefData));
NPP_PORT_DECL(BOOL, RemoveWindowSubclass, (HWND hWnd, SUBCLASSPROC pfnSubclass, UINT_PTR uIdSubclass));
NPP_PORT_DECL(WNDPROC, GetWindowSubclass, (HWND hWnd, SUBCLASSPROC pfnSubclass, UINT_PTR uIdSubclass, DWORD_PTR *pdwRefData));
NPP_PORT_DECL(int, ImageList_AddIcon, (HIMAGELIST himl, HICON hIcon));
NPP_PORT_DECL(int, ImageList_AddMasked, (HIMAGELIST himl, HBITMAP hbmImage, COLORREF crMask));
NPP_PORT_DECL(HIMAGELIST, ImageList_Create, (int cx, int cy, int uFlags, int nInitial, int nGrow));
NPP_PORT_DECL(BOOL, ImageList_Destroy, (HIMAGELIST himl));
NPP_PORT_DECL(BOOL, ImageList_DragMove, (HIMAGELIST himl, int iOldX, int iOldY, int iNewX, int iNewY));
NPP_PORT_DECL(BOOL, ImageList_DragShowNolock, (HIMAGELIST himl, int iOldX, int iOldY, int dx, int dy));
NPP_PORT_DECL(BOOL, ImageList_Draw, (HIMAGELIST himl, int i, HDC hdc, int x, int y, int dx, int dy, UINT rop));
NPP_PORT_DECL(BOOL, ImageList_EndDrag, (void));
NPP_PORT_DECL(HICON, ImageList_GetIcon, (HIMAGELIST himl, int i));
NPP_PORT_DECL(BOOL, ImageList_GetIconSize, (HIMAGELIST himl, int *cx, int *cy));
NPP_PORT_DECL(BOOL, ImageList_RemoveAll, (HIMAGELIST himl));
NPP_PORT_DECL(int, ImageList_ReplaceIcon, (HIMAGELIST himl, int i, HICON hIcon));
NPP_PORT_DECL(BOOL, ImageList_SetIconSize, (HIMAGELIST himl, int cx, int cy));
NPP_PORT_DECL(BOOL, ListView_DeleteAllItems, (HWND hwndLV));
NPP_PORT_DECL(BOOL, ListView_DeleteColumn, (HWND hwndLV, int iCol));
NPP_PORT_DECL(BOOL, ListView_DeleteItem, (HWND hwndLV, int iItem));
NPP_PORT_DECL(BOOL, ListView_EnableGroupView, (HWND hwndLV, BOOL bEnable));
NPP_PORT_DECL(BOOL, ListView_EnsureVisible, (HWND hwndLV, int iItem, BOOL bPartialOK));
NPP_PORT_DECL(int, ListView_GetColumnWidth, (HWND hwndLV, int iCol));
NPP_PORT_DECL(DWORD, ListView_GetExtendedListViewStyle, (HWND hwndLV));
NPP_PORT_DECL(BOOL, ListView_GetGroupRect, (HWND hwndLV, int iGroupId, LPRECT prc));
NPP_PORT_DECL(HWND, ListView_GetHeader, (HWND hwndLV));
NPP_PORT_DECL(BOOL, ListView_GetItem, (HWND hwndLV, int iItem, LVITEM *pitem));
NPP_PORT_DECL(int, ListView_GetItemCount, (HWND hwndLV));
NPP_PORT_DECL(BOOL, ListView_GetItemIndexRect, (HWND hwndLV, LVITEMINDEX *pli, int iSubItem, LPRECT prc));
NPP_PORT_DECL(BOOL, ListView_GetItemRect, (HWND hwndLV, int iItem, LPRECT prc));
NPP_PORT_DECL(UINT, ListView_GetItemState, (HWND hwndLV, int iItem, UINT uMask));
NPP_PORT_DECL(int, ListView_GetItemText, (HWND hwndLV, int iItem, LPWSTR pszText, int cchTextMax));
NPP_PORT_DECL(int, ListView_GetNextItem, (HWND hwndLV, int iStart, UINT uFlags));
NPP_PORT_DECL(int, ListView_GetSelectedCount, (HWND hwndLV));
NPP_PORT_DECL(int, ListView_GetSelectionMark, (HWND hwndLV));
NPP_PORT_DECL(int, ListView_GetStringWidth, (HWND hwndLV, LPCWSTR pszText));
NPP_PORT_DECL(int, ListView_InsertColumn, (HWND hwndLV, int iCol, const LV_COLUMN *pcol));
NPP_PORT_DECL(int, ListView_InsertGroup, (HWND hwndLV, int iGroupId, const LVGROUP *pgrp));
NPP_PORT_DECL(int, ListView_InsertItem, (HWND hwndLV, const LVITEM *pitem));
NPP_PORT_DECL(BOOL, ListView_RedrawItems, (HWND hwndLV, int iFirst, int iLast, UINT uFlags));
NPP_PORT_DECL(BOOL, ListView_SetBkColor, (HWND hwndLV, COLORREF clrBk));
NPP_PORT_DECL(BOOL, ListView_SetColumn, (HWND hwndLV, int iCol, const LV_COLUMN *pcol));
NPP_PORT_DECL(int, ListView_SetColumnWidth, (HWND hwndLV, int iCol, int cWidth));
NPP_PORT_DECL_VOID(ListView_SetExtendedListViewStyle, (HWND hwndLV, DWORD dwExStyle));
NPP_PORT_DECL(BOOL, ListView_SetImageList, (HWND hwndLV, HIMAGELIST himl, int iImageList));
NPP_PORT_DECL(BOOL, ListView_SetItem, (HWND hwndLV, const LVITEM *pitem));
NPP_PORT_DECL(BOOL, ListView_SetItemCount, (HWND hwndLV, int cItems));
NPP_PORT_DECL(BOOL, ListView_SetItemCountEx, (HWND hwndLV, int cItems, DWORD dwFlags));
NPP_PORT_DECL(BOOL, ListView_SetItemState, (HWND hwndLV, int iItem, UINT uState, UINT uMask));
NPP_PORT_DECL(BOOL, ListView_SetItemText, (HWND hwndLV, int iItem, const LVITEM *pitem));
NPP_PORT_DECL(BOOL, ListView_SetSelectionMark, (HWND hwndLV, int iIndex));
NPP_PORT_DECL(BOOL, ListView_SetTextBkColor, (HWND hwndLV, COLORREF clrTextBk));
NPP_PORT_DECL(BOOL, ListView_SetTextColor, (HWND hwndLV, COLORREF clrText));
NPP_PORT_DECL_VOID(ListView_SortItemsEx, (HWND hwndLV, PFNTVCOMPARE pfnCompare, LPARAM lParam));
NPP_PORT_DECL(HWND, TabCtrl_GetCurFocus, (HWND hwndTab));
NPP_PORT_DECL(int, TabCtrl_GetCurSel, (HWND hwndTab));
NPP_PORT_DECL(HIMAGELIST, TabCtrl_GetImageList, (HWND hwndTab));
NPP_PORT_DECL(BOOL, TabCtrl_GetItem, (HWND hwndTab, TCITEM *pItem));
NPP_PORT_DECL(int, TabCtrl_GetItemCount, (HWND hwndTab));
NPP_PORT_DECL(BOOL, TabCtrl_GetItemRect, (HWND hwndTab, int iTab, LPRECT prc));
NPP_PORT_DECL(int, TabCtrl_GetRowCount, (HWND hwndTab));
NPP_PORT_DECL(int, TabCtrl_SetCurSel, (HWND hwndTab, int iTab));
NPP_PORT_DECL(BOOL, TabCtrl_SetItem, (HWND hwndTab, TCITEM *pItem));
NPP_PORT_DECL(BOOL, TabCtrl_SetItemSize, (HWND hwndTab, int iTab, const SIZE *psize));
NPP_PORT_DECL(BOOL, TreeView_DeleteAllItems, (HWND hwndTV));
NPP_PORT_DECL(BOOL, TreeView_EditLabel, (HWND hwndTV, HTREEITEM hTVItem, LPCWSTR lpszItem));
NPP_PORT_DECL(BOOL, TreeView_Expand, (HWND hwndTV, HTREEITEM hTVItem, UINT uCode));
NPP_PORT_DECL(UINT, TreeView_GetItemState, (HWND hwndTV, HTREEITEM hTVItem, UINT uMask));
NPP_PORT_DECL(HTREEITEM, TreeView_GetNextItem, (HWND hwndTV, HTREEITEM hTVItem, UINT uCode));
NPP_PORT_DECL(HWND, TreeView_HitTest, (HWND hwndTV, const POINT *pt, TVHITTESTINFO *phtvht));
NPP_PORT_DECL(BOOL, TreeView_SelectItem, (HWND hwndTV, HTREEITEM hTVItem));
NPP_PORT_DECL(BOOL, TreeView_SetBkColor, (HWND hwndTV, COLORREF clrBk));
NPP_PORT_DECL(BOOL, TreeView_SetItem, (HWND hwndTV, HTREEITEM hTVItem, TVITEM *pTVItem));
NPP_PORT_DECL(int, TreeView_SetItemHeight, (HWND hwndTV, int iHeight));
NPP_PORT_DECL(BOOL, TreeView_SetTextColor, (HWND hwndTV, COLORREF clrText));
NPP_PORT_DECL(int, Header_GetItemCount, (HWND hwndHeader));
NPP_PORT_DECL(BOOL, Header_GetItemRect, (HWND hwndHeader, int iItem, LPRECT lprc));
NPP_PORT_DECL(HRESULT, TaskDialogIndirect, (const TASKDIALOGCONFIG *pTaskConfig, int *pnTaskButtonID));


// --- shell32 / ole32 / combase ---------------------------------------------

NPP_PORT_DECL(HINSTANCE, ShellExecuteW, (HWND hwnd, LPCWSTR lpOperation, LPCWSTR lpFile, LPCWSTR lpParameters, LPCWSTR lpDirectory, int nShowCmd));
NPP_PORT_DECL(BOOL, ShellExecuteExW, (SHELLEXECUTEINFO *pExecInfo));
NPP_PORT_DECL(int, SHCreateDirectoryW, (LPCWSTR lpPath, LPSECURITY_ATTRIBUTES lpSecurityAttributes));
NPP_PORT_DECL(int, SHFileOperationW, (SHFILEOPSTRUCTW *lpFileOp));
NPP_PORT_DECL(HRESULT, SHGetFolderPathW, (HWND hwnd, int nFolder, HINSTANCE hToken, DWORD dwFlags, LPWSTR pszPath));
NPP_PORT_DECL(HRESULT, SHOpenFolderAndSelectItems, (const LPITEMIDLIST pidlFolder, DWORD cidl, DWORD dwFlags, void *pvm));
NPP_PORT_DECL(HRESULT, SHParseDisplayName, (LPCWSTR pszName, IBindCtx *pbc, LPITEMIDLIST *ppidl, UINT dwFlags, UINT *pchEaten));
NPP_PORT_DECL(HRESULT, CoInitialize, (LPVOID pvReserved));
NPP_PORT_DECL(HRESULT, CoInitializeEx, (LPVOID pvReserved, DWORD dwCoInit));
NPP_PORT_DECL_VOID(CoUninitialize, (void));
NPP_PORT_DECL(HRESULT, CoCreateInstance, (REFCLSID rclsid, LPUNKNOWN pUnkOuter, DWORD dwClsContext, REFIID riid, LPVOID *ppv));
NPP_PORT_DECL(HRESULT, CoCreateGuid, (GUID *pguid));
NPP_PORT_DECL_VOID(CoTaskMemFree, (LPVOID pv));
NPP_PORT_DECL(int, StringFromGUID2, (REFGUID rguid, LPWSTR lpsz, int cch));
NPP_PORT_DECL(int, CompareStringOrdinal, (LPCWSTR lpString1, int len1, LPCWSTR lpString2, int len2, BOOL bIgnoreCase));
NPP_PORT_DECL(int, LCMapStringEx, (LPCWSTR lpLocaleName, DWORD dwMapFlags, LPCWSTR lpSrcStr, int cchSrc, LPWSTR lpDestStr, int cchDest, void *lpVersionInformation, void *lpReserved, LPARAM sortHandle));
NPP_PORT_DECL(BOOL, IsNetworkAlive, (void));
NPP_PORT_DECL(BOOL, IsDestinationReachable, (LPCWSTR lpDestination, UINT ulTimeout));
NPP_PORT_DECL(BOOL, InternetCrackUrl, (LPCWSTR lpszUrl, LPWSTR lpszUrlExpanded, LPDWORD lpdwUrlCch, LPDWORD lpdwFlags));
NPP_PORT_DECL(int, GetACP, (void));
NPP_PORT_DECL(BOOL, AllocateAndInitializeSid, (PSID_IDENTIFIER_AUTHORITY pIdentifierAuthority, DWORD dwSubAuthorityCount, DWORD dwSubAuthority0, DWORD dwSubAuthority1, DWORD dwSubAuthority2, DWORD dwSubAuthority3, DWORD dwSubAuthority4, DWORD dwSubAuthority5, DWORD dwSubAuthority6, DWORD dwSubAuthority7, PSID pSid));
NPP_PORT_DECL(BOOL, CheckTokenMembership, (HANDLE TokenHandle, PSID SidToCheck, BOOL *IsMember));
NPP_PORT_DECL(DWORD, GetSidSubAuthority, (PSID Sid, DWORD dwSubAuthority));
NPP_PORT_DECL(DWORD, GetSidSubAuthorityCount, (PSID Sid));
NPP_PORT_DECL(BOOL, GetTokenInformation, (HANDLE TokenHandle, TOKEN_INFORMATION_CLASS TokenInformationClass, LPVOID TokenInformation, DWORD TokenInformationLength, PDWORD ReturnLength));
NPP_PORT_DECL(BOOL, OpenProcessToken, (HANDLE ProcessHandle, DWORD DesiredAccess, PHANDLE TokenHandle));
NPP_PORT_DECL(BOOL, FreeSid, (PSID Sid));
NPP_PORT_DECL(BOOL, GetProductInfo, (DWORD dwProductType, DWORD dwMajorVersion, DWORD dwMinorVersion, DWORD dwReserved, DWORD *pdwTypeCodeMask, DWORD *pdwTypeCode));
NPP_PORT_DECL(BOOL, Wow64EnableWow64FsRedirection, (HANDLE hWow64Process, BOOL bEnable));
NPP_PORT_DECL(BOOL, Wow64DisableWow64FsRedirection, (HANDLE hWow64Process));
NPP_PORT_DECL(BOOL, RegisterApplicationRestart, (HANDLE hProcess, LPCWSTR lpCommandLine));
NPP_PORT_DECL(BOOL, UnregisterApplicationRestart, (HANDLE hProcess));
NPP_PORT_DECL(BOOL, GetApplicationRestartSettings, (HANDLE hProcess, PAPPLICATION_RESTART_SETTINGS pRestartSettings));


// --- crypt32 / wintrust / bcrypt -------------------------------------------

NPP_PORT_DECL(BOOL, CertCloseStore, (HCERTSTORE hStore, DWORD dwFlags));
NPP_PORT_DECL(PCCERT_CONTEXT, CertFindCertificateInStore, (HCERTSTORE hCertStore, DWORD dwCertType, DWORD dwIssuer, DWORD dwFindType, const void *pvFindPara, DWORD dwFindFlags));
NPP_PORT_DECL(BOOL, CertFreeCertificateContext, (PCCERT_CONTEXT pCertContext));
NPP_PORT_DECL(BOOL, CertGetCertificateContextProperty, (PCCERT_CONTEXT pCertContext, DWORD dwPropId, void *pvData, DWORD *pcbData));
NPP_PORT_DECL(DWORD, CertGetNameString, (PCCERT_CONTEXT pCertContext, DWORD dwType, DWORD dwFlags, void *pvIssuer, WCHAR *pszNameString));
NPP_PORT_DECL(DWORD, CertNameToStr, (DWORD dwCertEncodingType, DWORD dwStrType, const void *pvCertName, DWORD dwFlags, WCHAR *pszNameString, DWORD cchNameString));
NPP_PORT_DECL(BOOL, CryptAcquireContext, (HCRYPTPROV *phProv, LPCWSTR szContainer, LPCWSTR szProvider, DWORD dwProvType, DWORD dwFlags));
NPP_PORT_DECL(BOOL, CryptCreateHash, (HCRYPTPROV hProv, DWORD algid, DWORD dwFlags, const BYTE *pbKey, DWORD dwKeyLen, HCRYPTHASH *phHash));
NPP_PORT_DECL(BOOL, CryptDestroyHash, (HCRYPTHASH hHash));
NPP_PORT_DECL(BOOL, CryptGetHashParam, (HCRYPTHASH hHash, DWORD dwParamType, BYTE *pbData, DWORD *pdwDataLen, DWORD dwFlags));
NPP_PORT_DECL(BOOL, CryptHashData, (HCRYPTHASH hHash, const BYTE *pbData, DWORD dwDataLen, DWORD dwFlags));
NPP_PORT_DECL(BOOL, CryptMsgClose, (HCRYPTMSG hCryptMsg));
NPP_PORT_DECL(BOOL, CryptMsgGetParam, (HCRYPTMSG hCryptMsg, DWORD dwParamType, DWORD dwIndex, void *pvData, DWORD *pcbData, DWORD dwFlags));
NPP_PORT_DECL(BOOL, CryptQueryObject, (DWORD dwObjectType, const void *pvObject, DWORD dwExpectedObjectType, DWORD dwFlags, HCERTSTORE *phCertStore, void **ppvContext, void **ppvCollection));
NPP_PORT_DECL(BOOL, CryptReleaseContext, (HCRYPTPROV hProv, DWORD dwFlags));
NPP_PORT_DECL(long, WinVerifyTrust, (HWND hwnd, LPCGUID pgActionID, LPVOID pWVTData));
NPP_PORT_DECL(long, BCryptOpenAlgorithmProvider, (void **phAlgorithm, LPCWSTR pszAlgId, LPCWSTR pszImplementation, DWORD dwFlags));
NPP_PORT_DECL(long, BCryptCloseAlgorithmProvider, (void *hAlgorithm, DWORD dwFlags));
NPP_PORT_DECL(long, BCryptCreateHash, (void *hAlgorithm, void **phHash, void *pbSecret, DWORD cbSecret, DWORD dwFlags));
NPP_PORT_DECL(long, BCryptDestroyHash, (void *hHash));
NPP_PORT_DECL(long, BCryptHashData, (void *hHash, void *pbInput, DWORD cbInput, DWORD dwFlags));
NPP_PORT_DECL(long, BCryptFinishHash, (void *hHash, void *pbHash, DWORD cbHash, DWORD dwFlags));
NPP_PORT_DECL(long, BCryptGetProperty, (void *hObject, LPCWSTR pszProperty, void *pbOutput, DWORD cbOutput, DWORD *pcbResult, DWORD dwFlags));


// --- MSVC-only C runtime ---------------------------------------------------
//
// These are not Win32 API, but they are Windows-only names, so they have no
// Linux replacement either and they belong to the same burn-down.

NPP_PORT_DECL(unsigned int, _beginthreadex, (void *security, unsigned int stack_size, unsigned int (CALLBACK *start_address)(void *), void *arglist, unsigned int initflags, unsigned int *thrdaddr));
NPP_PORT_DECL(unsigned short, _byteswap_ushort, (unsigned short value));
NPP_PORT_DECL(void *, _create_locale, (int category, const char *locale));
NPP_PORT_DECL(void, _free_locale, (void *locale));
NPP_PORT_DECL(int, _set_se_translator, (const char *name));
NPP_PORT_DECL(int, _stricmp, (const char *s1, const char *s2));
NPP_PORT_DECL(int, _strnicmp, (const char *s1, const char *s2, size_t count));
NPP_PORT_DECL(int, _wcsicmp, (const wchar_t *s1, const wchar_t *s2));
NPP_PORT_DECL(int, _wcsnicmp, (const wchar_t *s1, const wchar_t *s2, size_t count));
NPP_PORT_DECL(FILE *, _wfopen, (const wchar_t *filename, const wchar_t *mode));
NPP_PORT_DECL(int, _wtoi, (const wchar_t *wch));
NPP_PORT_DECL(int, _wsplitpath_s, (const wchar_t *path, wchar_t *drive, size_t driveSize, wchar_t *dir, size_t dirSize, wchar_t *fname, size_t fnameSize, wchar_t *ext, size_t extSize));
NPP_PORT_DECL(long long, _timeStamp, (void));
NPP_PORT_DECL(int, itoa, (int value, char *buffer, int base));
NPP_PORT_DECL(wchar_t *, _itow, (int value, wchar_t *buffer, int base));
NPP_PORT_DECL(int, wcscpy_s, (wchar_t *dest, rsize_t destsz, const wchar_t *src));
NPP_PORT_DECL(int, wcsncpy_s, (wchar_t *dest, rsize_t destsz, const wchar_t *src, size_t count));
NPP_PORT_DECL(int, wcscat_s, (wchar_t *dest, rsize_t destsz, const wchar_t *src));
NPP_PORT_DECL(size_t, wcsnlen_s, (const wchar_t *str, size_t maxsize));
NPP_PORT_DECL(int, sprintf_s, (char *buffer, size_t sizeOfBuffer, const char *format, ...));
NPP_PORT_DECL(int, swprintf_s, (wchar_t *buffer, size_t sizeOfBuffer, const wchar_t *format, ...));
NPP_PORT_DECL(int, strcpy_s, (char *dest, rsize_t dmax, const char *src));
NPP_PORT_DECL(int, strncpy_s, (char *dest, rsize_t dmax, const char *src, size_t count));
NPP_PORT_DECL(int, memcpy_s, (void *dest, rsize_t destsz, const void *src, rsize_t count));

// --- second wave: the APIs that only became visible once the first wave of
// declarations let the translation units parse far enough to reach them.

NPP_PORT_DECL(BOOL, BringWindowToTop, (HWND hWnd))
NPP_PORT_DECL_VOID(BufferedPaintStopAllAnimations, (HWND hWnd))
NPP_PORT_DECL(BOOL, Button_GetIdealSize, (HWND hwnd, PSIZE ppsize))
NPP_PORT_DECL(BOOL, ChangeClipboardChain, (HWND hWndNext, HWND hWndPrev))
NPP_PORT_DECL(BOOL, ConvertStringSecurityDescriptorToSecurityDescriptorW, (LPCWSTR StringSecurityDescriptor, DWORD StringSdRevision, LPSECURITY_DESCRIPTOR *SecurityDescriptor, LPULONG SecurityDescriptorSize))
NPP_PORT_DECL(BOOL, CreateCaret, (HWND hWnd, HBITMAP hBitmap))
NPP_PORT_DECL(HANDLE, CreateMutexW, (LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner, LPCWSTR lpName))
NPP_PORT_DECL(LRESULT, DefWindowProcW, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam))
NPP_PORT_DECL(BOOL, DestroyCaret, (void))
NPP_PORT_DECL(long, DialogBoxIndirectParamW, (HINSTANCE hInstance, const DLGTEMPLATE *lpTemplate, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM lParam))
NPP_PORT_DECL(long, DialogBoxParamW, (HINSTANCE hInstance, LPCWSTR lpTemplateName, HWND hWndParent, DLGPROC lpDialogFunc, LPARAM lParam))
NPP_PORT_DECL(BOOL, DrawIconEx, (HDC hdc, int xLeft, int yTop, HICON hIcon, int cxWidth, int cyWidth, int istepIfAniCur, UINT wFlags))
NPP_PORT_DECL(BOOL, FileTimeToLocalFileTime, (const FILETIME *lpFileTime, LPFILETIME lpLocalFileTime))
NPP_PORT_DECL(HANDLE, GetPropW, (HWND hWnd, LPCWSTR lpString))
NPP_PORT_DECL(int, GetScrollPos, (HWND hWnd, int nBar))
NPP_PORT_DECL_VOID(GetScrollRange, (HWND hWnd, int nBar, LPDWORD lpMin, LPDWORD lpMax))
NPP_PORT_DECL(BOOL, GetTextExtentPointW, (HDC hdc, LPCWSTR lpString, int cString, LPSIZE psiz))
NPP_PORT_DECL(DWORD, GetVersion, (void))
NPP_PORT_DECL(BOOL, Header_GetItem, (HWND hwnd, UINT uItem, LPHEADERITEM pitem))
NPP_PORT_DECL(BOOL, ImageList_GetImageInfo, (HIMAGELIST himl, int i, LPIMAGEINFO pim))
NPP_PORT_DECL(HIMC, ImmGetContext, (HWND hWnd))
NPP_PORT_DECL(HIMAGELIST, ListView_GetImageList, (HWND hwndLV))
NPP_PORT_DECL(int, ListView_HitTest, (HWND hwndLV, LPLVHITTESTINFO iht))
NPP_PORT_DECL(int, ListView_SubItemHitTest, (HWND hwndLV, LPLVHITTESTINFO iht))
NPP_PORT_DECL(LPVOID, LockResource, (HGLOBAL hResData))
NPP_PORT_DECL(BOOL, OffsetWindowOrgEx, (HWND hWnd, int x, int y, LPPOINT lppt))
NPP_PORT_DECL(long, PathCombine, (LPWSTR lpPath, LPCWSTR lpFile1, LPCWSTR lpFile2))
NPP_PORT_DECL(BOOL, ReleaseMutex, (HANDLE hMutex))
NPP_PORT_DECL(HANDLE, RemovePropW, (HWND hWnd, LPCWSTR lpString))
NPP_PORT_DECL(BOOL, ResetEvent, (HANDLE hEvent))
NPP_PORT_DECL(BOOL, ScrollWindow, (HWND hWnd, int xScroll, int yScroll, int cwScroll, int chScroll, const RECT *prcScroll, const RECT *prcClip, HRGN hrgnUpdate))
NPP_PORT_DECL(HWND, SetClipboardViewer, (HWND hWndNewOwner))
NPP_PORT_DECL(BOOL, SetWindowOrgEx, (HWND hWnd, int x, int y, LPPOINT lppt))
NPP_PORT_DECL(BOOL, TabCtrl_SetPadding, (HWND hwndTab, int iImageWidth, int iImageHeight, int iPadding, int iTabWidth))
NPP_PORT_DECL(BOOL, TreeView_DeleteItem, (HWND hwndTV, HTREEITEM hTVItem))
NPP_PORT_DECL(HTREEITEM, TreeView_GetChild, (HWND hwndTV, HTREEITEM hTVItem))
NPP_PORT_DECL(BOOL, TreeView_GetItem, (HWND hwndTV, HTREEITEM hTVItem, TVITEM *pTVItem))
NPP_PORT_DECL(BOOL, TreeView_GetItemRect, (HWND hwndTV, HTREEITEM hTVItem, RECT *prc))
NPP_PORT_DECL(HTREEITEM, TreeView_GetParent, (HWND hwndTV, HTREEITEM hTVItem))
NPP_PORT_DECL(HTREEITEM, TreeView_GetPrevSibling, (HWND hwndTV, HTREEITEM hTVItem))
NPP_PORT_DECL(HTREEITEM, TreeView_GetRoot, (HWND hwndTV))
NPP_PORT_DECL(HTREEITEM, TreeView_GetSelection, (HWND hwndTV))
NPP_PORT_DECL(DWORD, WaitForMultipleObjects, (DWORD nCount, const HANDLE *lpHandles, BOOL bWaitAll, DWORD dwMilliseconds))
NPP_PORT_DECL(PIMAGE_NT_HEADERS, ImageNtHeader, (void *addrHeader))

// --- third wave: the TCHAR-generic spellings and the remaining APIs.
//
// On Windows the generic name (SendMessage) is a macro that expands to the
// "W" variant; Notepad++ calls the generic spelling 1218 times for
// SendMessage alone.  Each generic spelling is declared here under its own
// name, so that it shows up in the burn-down as its own call site.

NPP_PORT_DECL(LRESULT, SendMessage, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam))
NPP_PORT_DECL(LRESULT, SendDlgItemMessage, (HWND hDlg, int nIDDlgItem, UINT uMsg, WPARAM wParam, LPARAM lParam))
NPP_PORT_DECL(BOOL, PostMessage, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam))
NPP_PORT_DECL(int, DrawText, (HDC hdc, LPCTSTR lpchText, int cchText, RECT *lprc, UINT uFormat))
NPP_PORT_DECL(int, MessageBox, (HWND hWnd, LPCTSTR lpText, LPCTSTR lpCaption, UINT uType))
NPP_PORT_DECL(BOOL, SetWindowText, (HWND hWnd, LPCTSTR lpString))
NPP_PORT_DECL(int, GetWindowText, (HWND hWnd, LPTSTR lpString, int nMaxCount))
NPP_PORT_DECL(int, GetWindowTextLength, (HWND hWnd))
NPP_PORT_DECL(HWND, CreateWindow, (LPCTSTR lpClassName, LPCTSTR lpWindowName, DWORD dwStyle, int X, int Y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam))
NPP_PORT_DECL(HWND, FindWindow, (LPCTSTR lpClassName, LPCTSTR lpWindowName))
NPP_PORT_DECL(HWND, FindWindowEx, (HWND hWndParent, HWND hWndChildAfter, LPCTSTR lpszClass, LPCTSTR lpszWindow))
NPP_PORT_DECL(long, GetWindowLong, (HWND hWnd, int nIndex))
NPP_PORT_DECL(LONG_PTR, SetWindowLongPtr, (HWND hWnd, int nIndex, LONG_PTR dwNewLong))
NPP_PORT_DECL(BOOL, GetDlgItemText, (HWND hDlg, int nIDDlgItem, LPTSTR lpString, int nMaxCount))
NPP_PORT_DECL(BOOL, SetDlgItemText, (HWND hDlg, int nIDDlgItem, LPCTSTR lpString))
NPP_PORT_DECL(BOOL, GetMenuItemInfo, (HMENU hMenu, UINT uItem, BOOL bGetByPosition, PMENUITEMINFO lpItemInfo))
NPP_PORT_DECL(int, GetMenuString, (HMENU hMenu, UINT uIDItem, LPTSTR lpString, int cchMax, UINT uFlag))
NPP_PORT_DECL(BOOL, InsertMenu, (HMENU hMenu, UINT uPosition, UINT uFlags, LPCTSTR lpString))
NPP_PORT_DECL(BOOL, ModifyMenu, (HMENU hMenu, UINT uPosition, UINT uModify, LPCTSTR lpString))
NPP_PORT_DECL(BOOL, DeleteMenu, (HMENU hMenu, UINT uPosition))
NPP_PORT_DECL(BOOL, SetMenuItemInfo, (HMENU hMenu, UINT uItem, BOOL bByPosition, const MENUITEMINFO *lpmii))
NPP_PORT_DECL(HWND, ClientToScreen, (HWND hWnd, LPPOINT lpPoint))
NPP_PORT_DECL(BOOL, ScreenToClient, (HWND hWnd, LPPOINT lpPoint))
NPP_PORT_DECL(BOOL, SetCursor, (HCURSOR hCursor))
NPP_PORT_DECL(HDC, BeginPaint, (HWND hWnd, PAINTSTRUCT *lpPaint))
NPP_PORT_DECL(BOOL, EndPaint, (HWND hWnd, PAINTSTRUCT *lpPaint))
NPP_PORT_DECL(HDWP, BeginDeferWindowPos, (int nNumWindows))
NPP_PORT_DECL(HDWP, DeferWindowPos, (HDWP hWinPosInfo, HWND hWnd, HWND hWndInsertAfter, int x, int y, int cx, int cy, UINT uFlags))
NPP_PORT_DECL(BOOL, EndDeferWindowPos, (HDWP hWinPosInfo))
NPP_PORT_DECL(BOOL, EmptyClipboard, (void))
NPP_PORT_DECL(BOOL, CloseClipboard, (void))
NPP_PORT_DECL(BOOL, CloseHandle, (HANDLE hObject))
NPP_PORT_DECL(BOOL, CloseThemeData, (HTHEME hTheme))
NPP_PORT_DECL(HTHEME, OpenThemeData, (HWND hwnd, LPCWSTR pszSubAppName))
NPP_PORT_DECL(HRESULT, DrawThemeBackground, (HTHEME hTheme, HDC hdc, RECT *pRect, int iPart, int iState, const RECT *pClipRect))
NPP_PORT_DECL(HRESULT, DrawThemeTextEx, (HTHEME hTheme, HDC hdc, int iPosX, int iPosY, DWORD cchText, LPWSTR pchText, int cchMaxText, DWORD dwFlags, const RECT *pRect, int *piTextWidth))
NPP_PORT_DECL(HRESULT, GetThemePartSize, (HTHEME hTheme, int iPart, int iState, int *pcx, int *pcy, const RECT *pRect))
NPP_PORT_DECL(COLORREF, ColorHLSToRGB, (COLORREF hue, COLORREF lum, COLORREF sat))
NPP_PORT_DECL(COLORREF, ColorRGBToHLS, (COLORREF rgb, COLORREF *phue, COLORREF *plum, COLORREF *psat))
NPP_PORT_DECL(BOOL, CopyFile, (LPCTSTR lpExistingFileName, LPCTSTR lpNewFileName, BOOL bFailIfExists))
NPP_PORT_DECL(BOOL, ReplaceFile, (LPCTSTR lpReplacedFileName, LPCTSTR lpReplacementFileName, LPCTSTR lpBackupFileName, DWORD dwReplaceFlags, LPVOID lpExclude, LPVOID lpReserved))
NPP_PORT_DECL(BOOL, MoveFileEx, (LPCTSTR lpExistingFileName, LPCTSTR lpNewFileName, DWORD dwFlags))
NPP_PORT_DECL(BOOL, CreateDirectory, (LPCTSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes))
NPP_PORT_DECL(BOOL, DeleteFile, (LPCTSTR lpFileName))
NPP_PORT_DECL(DWORD, GetFileAttributes, (LPCTSTR lpFileName))
NPP_PORT_DECL(BOOL, GetFileAttributesEx, (LPCTSTR lpFileName, int iInfoLevelId, LPVOID lpFileInformation))
NPP_PORT_DECL(BOOL, SetFileAttributes, (LPCTSTR lpFileName, DWORD dwFileAttributes))
NPP_PORT_DECL(HANDLE, FindFirstFile, (LPCTSTR lpFileName, LPWIN32_FIND_DATAW lpFindData))
NPP_PORT_DECL(BOOL, FindNextFile, (HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindData))
NPP_PORT_DECL(DWORD, ExpandEnvironmentStrings, (LPCTSTR lpSrc, LPTSTR lpDst, DWORD dwSize))
NPP_PORT_DECL_VOID(GetSystemTimeAsFileTime, (LPFILETIME lpSystemTimeAsFileTime))
NPP_PORT_DECL_VOID(GetLocalTime, (LPSYSTEMTIME lpSystemTime))
NPP_PORT_DECL(DWORD, GetCurrentDirectory, (DWORD nBufferLength, LPTSTR lpBuffer))
NPP_PORT_DECL(DWORD, GetFullPathName, (LPCTSTR lpFileName, DWORD nBufferLength, LPTSTR lpBuffer, LPTSTR lpFilePart))
NPP_PORT_DECL(DWORD, GetLongPathName, (LPCTSTR lpShortPath, LPTSTR lpLongPath, DWORD cchBuffer))
NPP_PORT_DECL(DWORD, GetModuleFileName, (HMODULE hModule, LPTSTR lpFilename, DWORD nSize))
NPP_PORT_DECL(HMODULE, GetModuleHandle, (LPCTSTR lpModuleName))
NPP_PORT_DECL(HMODULE, LoadLibraryEx, (LPCTSTR lpLibFileName, HANDLE hFile, DWORD dwReserved))
NPP_PORT_DECL(BOOL, FreeLibrary, (HMODULE hLibModule))
NPP_PORT_DECL(BOOL, GetExitCodeProcess, (HANDLE hProcess, LPDWORD lpExitCode))
NPP_PORT_DECL(BOOL, GetVersionEx, (LPOSVERSIONINFOW lpVersionInfo))
NPP_PORT_DECL(HANDLE, CreateEvent, (LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCTSTR lpName))
NPP_PORT_DECL(BOOL, SetEvent, (HANDLE hEvent))
NPP_PORT_DECL(BOOL, SleepEx, (DWORD dwMilliseconds, BOOL bAlertable))
NPP_PORT_DECL(LONG, InterlockedIncrement, (LONG volatile *Addend))
NPP_PORT_DECL(LONG, InterlockedDecrement, (LONG volatile *Addend))
NPP_PORT_DECL(BOOL, UnmapViewOfFile, (const void *lpBaseAddress))
NPP_PORT_DECL(HANDLE, CreateFileMapping, (HANDLE hFile, DWORD dwProtectFromCreate, DWORD dwDesiredAccess, LPCTSTR lpName, DWORD dwMaximumSizeHigh, DWORD dwMaximumSizeLow, LPVOID lpFileMappingAttributes))
NPP_PORT_DECL(BOOL, GetScrollBarInfo, (HWND hwnd, SCROLLBARINFO *psbi))
NPP_PORT_DECL(BOOL, GetTextMetrics, (HDC hdc, LPTEXTMETRIC lptm))
NPP_PORT_DECL(BOOL, GetTextExtentPoint, (HDC hdc, LPCTSTR lpString, int cString, LPSIZE psiz))
NPP_PORT_DECL(BOOL, GetTextExtentPoint32, (HDC hdc, LPCTSTR lpString, int cString, LPSIZE psiz))
NPP_PORT_DECL(int, GetObject, (HGDIOBJ h, int cb, void *pv))
NPP_PORT_DECL(BOOL, GetMonitorInfo, (HMONITOR hMonitor, LPMONITORINFO lpmi))
NPP_PORT_DECL(int, GetClassName, (HWND hWnd, LPTSTR lpClassName, int nMaxCount))
NPP_PORT_DECL(BOOL, InflateRect, (LPRECT lprc, const RECT *lprcSrc, const RECT *lprcInflate))
NPP_PORT_DECL(BOOL, ExtTextOut, (HDC hdc, int x, int y, UINT options, const RECT *lpRect, LPCTSTR lpString, UINT c, const void *lpDx))
NPP_PORT_DECL(BOOL, FrameRect, (HDC hdc, const RECT *lpRect, HBRUSH hbr))
NPP_PORT_DECL(int, SetBkColor, (HDC hdc, COLORREF crColor))
NPP_PORT_DECL(BOOL, SystemParametersInfo, (UINT uiParam, UINT uiParam2, PVOID pvParam, UINT fWinIni))
NPP_PORT_DECL(BOOL, SetSystemParametersInfo, (UINT uiParam, UINT uiParam2, PVOID pvParam, UINT fWinIni))
NPP_PORT_DECL(HINSTANCE, ShellExecute, (HWND hwnd, LPCWSTR lpOperation, LPCWSTR lpFile, LPCWSTR lpParameters, LPCWSTR lpDirectory, int nShowCmd))
NPP_PORT_DECL(BOOL, ShellExecuteEx, (SHELLEXECUTEINFO *pExecInfo))
NPP_PORT_DECL(BOOL, Shell_NotifyIcon, (DWORD dwMessage, NOTIFYICONDATA *pnid))
NPP_PORT_DECL(HHOOK, SetWindowsHookEx, (int idHook, HOOKPROC lpfn, HMODULE hMod, DWORD dwThreadId))
NPP_PORT_DECL(HCURSOR, LoadCursor, (HINSTANCE hInstance, LPCWSTR lpCursorName))
NPP_PORT_DECL(HICON, LoadIcon, (HINSTANCE hInstance, LPCWSTR lpIconName))
NPP_PORT_DECL(HGDIOBJ, LoadImage, (HINSTANCE hinst, LPCWSTR lpszName, HINSTANCE hinstLoad, UINT uType, int cxDesired, int cyDesired))
NPP_PORT_DECL(HMENU, LoadMenu, (HINSTANCE hInstance, LPCWSTR lpMenuName))
NPP_PORT_DECL(HGLOBAL, LoadResource, (HMODULE hModule, HRSRC hResInfo))
NPP_PORT_DECL(DWORD, SizeofResource, (HMODULE hModule, HRSRC hResInfo))
NPP_PORT_DECL(int, MultiByteToWideChar, (UINT CodePage, DWORD dwFlags, const char *lpMultiByteStr, int cbMultiByte, LPWSTR lpWideCharStr, int cchWideChar))
NPP_PORT_DECL(int, WideCharToMultiByte, (UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, int cchWideChar, LPSTR lpMultiByteStr, int cbMultiByte, const char *lpDefaultChar, LPBOOL lpUsedDefaultChar))
NPP_PORT_DECL(UINT, MapVirtualKeyW, (UINT uCode, UINT uMapType))
NPP_PORT_DECL(LONG, ImmGetCompositionString, (HIMC hIMC, DWORD dwIndex, LONG dwBufLen, LPVOID lpBuf))
NPP_PORT_DECL(BOOL, ImmReleaseContext, (HIMC hIMC))
NPP_PORT_DECL(int, MulDiv, (int nNumerator, int nDenominator, int nDivisor))
NPP_PORT_DECL(BOOL, CancelIo, (HANDLE hFile))
NPP_PORT_DECL(BOOL, GetFileVersionInfoSize, (LPCWSTR lpFilename, LPDWORD lpdwHandle))
NPP_PORT_DECL(DWORD, GetFinalPathNameByHandle, (HANDLE hFile, LPWSTR lpszFilePath, DWORD cchFilePath, DWORD dwFlags))
NPP_PORT_DECL(int, GetTimeFormat, (LCID Locale, DWORD dwFlags, const SYSTEMTIME *lpTime, LPCTSTR lpFormat, LPTSTR lpTimeStr, int cchTime))
NPP_PORT_DECL(int, GetDateFormat, (LCID Locale, DWORD dwFlags, const SYSTEMTIME *lpDate, LPCTSTR lpFormat, LPTSTR lpDateStr, int cchDate))
NPP_PORT_DECL(BOOL, PrintDlg, (HDC hdc))
NPP_PORT_DECL(BOOL, StartDoc, (HDC hdc))
NPP_PORT_DECL(BOOL, EndDoc, (HDC hdc))
NPP_PORT_DECL(BOOL, StartPage, (HDC hdc))
NPP_PORT_DECL(BOOL, EndPage, (HDC hdc))
NPP_PORT_DECL_VOID(ZeroMemory, (void *ptr, size_t size))
NPP_PORT_DECL(int, wsprintf, (LPTSTR lpOut, LPCTSTR lpFmt, ...))
NPP_PORT_DECL(int, wsprintfW, (LPWSTR lpOut, LPCWSTR lpFmt, ...))
NPP_PORT_DECL(long, RegCreateKeyEx, (HKEY hKey, LPCWSTR lpSubKey, DWORD Reserved, LPWSTR lpClass, DWORD dwOptions, DWORD samDesired, PHKEY phkResult))
NPP_PORT_DECL(long, RegDeleteValue, (HKEY hKey, LPCWSTR lpValueName))
NPP_PORT_DECL(long, RegEnumKeyEx, (HKEY hKey, DWORD dwIndex, LPWSTR lpName, LPDWORD lpcchName, LPWSTR lpClass, LPDWORD lpcchClass, LPDWORD lpftLastWriteTime))
NPP_PORT_DECL(long, RegOpenKeyEx, (HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions, PHKEY phkResult))
NPP_PORT_DECL(long, RegQueryInfoKey, (HKEY hKey, LPWSTR lpClass, LPDWORD lpcchClass, LPDWORD lpcchReserved, LPDWORD lpcchSubKeys, LPDWORD lpcchMaxSubKeyLen, LPDWORD lpcchMaxClassLen, LPDWORD lpftLastWriteTime))
NPP_PORT_DECL(long, RegQueryValueEx, (HKEY hKey, LPCWSTR lpValueName, LPDWORD lpdwReserved, LPDWORD lpdwType, LPBYTE lpData, LPDWORD lpcbData))
NPP_PORT_DECL(long, RegSetValueEx, (HKEY hKey, LPCWSTR lpValueName, DWORD Reserved, DWORD dwType, const BYTE *lpData, DWORD cbData))
NPP_PORT_DECL(long, PathAppend, (LPTSTR pszPath, LPCWSTR pszMore))
NPP_PORT_DECL(BOOL, PathCompactPathEx, (LPTSTR pszPath, LPCWSTR pszLongPath, size_t cchPath))
NPP_PORT_DECL(BOOL, PathCompactPathExW, (LPWSTR pszPath, LPCWSTR pszLongPath, size_t cchPath))
NPP_PORT_DECL(HRESULT, PathCreateFromUrlW, (LPCWSTR pszUrl, void *pReserved, LPWSTR *pszFilePath, DWORD *pdwFilePath, DWORD dwFlags))
NPP_PORT_DECL(LPTSTR, PathFindExtension, (LPCTSTR pszPath))
NPP_PORT_DECL(LPTSTR, PathFindFileName, (LPCTSTR pszPath))
NPP_PORT_DECL(LPTSTR, PathFindFileNameW, (LPCWSTR pszPath, LPWSTR pszFile))
NPP_PORT_DECL(int, PathGetDriveNumber, (LPCTSTR pszPath))
NPP_PORT_DECL(BOOL, PathIsRelative, (LPCWSTR pszPath))
NPP_PORT_DECL(BOOL, PathRemoveExtension, (LPTSTR pszPath))
NPP_PORT_DECL(BOOL, PathRemoveFileSpec, (LPTSTR pszFile))
NPP_PORT_DECL(BOOL, PathRemoveFileSpecW, (LPWSTR pszFile))
NPP_PORT_DECL(double, _wcstod_l, (const wchar_t *nptr, wchar_t **endptr, _locale_t loc))

#endif  // NPP_COMPAT_H
