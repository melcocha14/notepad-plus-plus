// t_converters.cpp - standalone harness for the four portable WcharMbcsConvertor
// methods (port/converters-spec.md).
//
// HONESTY NOTE (asked for by the spec): this binary does NOT include or link the
// application. WcharMbcsConvertor lives in Common.h, whose Win32 surface
// (HWND, CP_UTF8 defaults, ScopedCOMInit, ...) cannot compile in a standalone
// translation unit without the platform compat shim and the whole include graph
// of the Windows build. What is tested here is therefore the LOGIC SHAPE of the
// portable branches:
//
//   * the StringBuffer contract (sizeTo(n) allocates n + 1 elements and sets
//     _dataLen = n, so getSizeW()/getSizeA() observe the chosen _dataLen,
//     terminator counted or not), replicated verbatim from Common.h:95-127;
//   * the exact terminator/NUL-placement and offset-mapping rules the portable
//     branches in Common.cpp implement, calling the SAME underlying primitives
//     (npp::unicode::utf8ToWideCString, utf8ToWidePartial, utf8ToWide,
//     wideToUtf8CString, wideToUtf8, utf8OffsetToWideOffset,
//     wideOffsetToUtf8Offset) through the same shapes;
//   * the deliberate asymmetry between the two offset-mapping overloads
//     (method 2 accepts *mend == length, method 4 rejects it).
//
// It is NOT the real class: a regression would have to touch Common.cpp itself
// to escape this harness. The real class is compile-verified on Linux by the
// burndown seam compile (the portable branches compile as real code there);
// its behaviour is verified here in shape only.

#include "npp_unicode.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

int g_caseCount = 0;
int g_failureCount = 0;

void report(const char* name, bool ok, const std::string& observed)
{
    ++g_caseCount;
    if (ok)
    {
        std::printf("PASS  %-30s %s\n", name, observed.c_str());
    }
    else
    {
        ++g_failureCount;
        std::printf("FAIL  %-30s %s\n", name, observed.c_str());
    }
}

// ---------------------------------------------------------------------------
// The StringBuffer contract, replicated verbatim from Common.h:95-127, minus
// the template: char and wchar_t are the only instantiations the class uses.
// ---------------------------------------------------------------------------

template <typename T>
class StringBuffer final
{
public:
    ~StringBuffer() { if (_allocLen) delete[] _str; }

    void sizeTo(size_t size)
    {
        if (_allocLen < size + 1)
        {
            if (_allocLen)
                delete[] _str;
            _allocLen = std::max<size_t>(size + 1, initSize);
            _str = new T[_allocLen]{};
        }
        _dataLen = size;
    }

    void empty()
    {
        static T nullStr = 0; // routines may return an empty string, with null terminator, without allocating memory; a pointer to this null character will be returned in that case
        if (_allocLen == 0)
            _str = &nullStr;
        else
            _str[0] = 0;
        _dataLen = 0;
    }

    size_t size() const { return _dataLen; }
    operator T* () { return _str; }
    operator const T* () const { return _str; }

protected:
    static constexpr int initSize = 1024;
    size_t _allocLen = 0;
    size_t _dataLen = 0;
    T* _str = nullptr;
};

// The buffer pair of the singleton, so consecutive calls overwrite each other
// exactly like WcharMbcsConvertor's do.
StringBuffer<char> g_multiByteStr;
StringBuffer<wchar_t> g_wideCharStr;

size_t getSizeW() { return g_wideCharStr.size(); }
size_t getSizeA() { return g_multiByteStr.size(); }

// ---------------------------------------------------------------------------
// The four method shapes. Each is a line-for-line transcription of the
// corresponding portable branch in PowerEditor/src/MISC/Common/Common.cpp
// (_wideCharStr/_multiByteStr bound to the harness singletons); a divergence
// between the two is a bug in one of them.
// ---------------------------------------------------------------------------

const wchar_t* char2wchar(const char* mbcs2Convert, int lenMbcs, int* pLenWc, int* pBytesNotProcessed)
{
    if (!mbcs2Convert)
        return nullptr;

    if (lenMbcs == 0 || (lenMbcs == -1 && mbcs2Convert[0] == 0))
    {
        g_wideCharStr.empty();
        return g_wideCharStr;
    }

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
            converted = npp::unicode::utf8ToWide(mbcs2Convert, static_cast<std::size_t>(lenMbcs));
            lenWc = static_cast<int>(converted.size());
        }
    }

    if (lenWc > 0)
    {
        g_wideCharStr.sizeTo(lenWc);
        wchar_t* const out = g_wideCharStr;
        std::copy(converted.begin(), converted.end(), out);
        if (lenMbcs == -1)
            g_wideCharStr[lenWc - 1] = '\0';
        else
            g_wideCharStr[lenWc] = '\0';
    }
    else
        g_wideCharStr.empty();

    if (pLenWc)
        *pLenWc = lenWc;
    if (pBytesNotProcessed)
        *pBytesNotProcessed = bytesNotProcessed;

    return g_wideCharStr;
}

const wchar_t* char2wchar(const char* mbcs2Convert, intptr_t* mstart, intptr_t* mend, int mbcsLen)
{
    if (!mbcs2Convert) return nullptr;

    if (mbcsLen == 0 || (mbcsLen == -1 && mbcs2Convert[0] == 0))
    {
        g_wideCharStr.empty();
        *mstart = 0;
        *mend = 0;
        return g_wideCharStr;
    }

    std::wstring converted;
    int len = 0;

    if (mbcsLen == -1)
    {
        converted = npp::unicode::utf8ToWideCString(mbcs2Convert);
        len = static_cast<int>(converted.size()) + 1;
    }
    else if (mbcsLen > 0)
    {
        converted = npp::unicode::utf8ToWide(mbcs2Convert, static_cast<std::size_t>(mbcsLen));
        len = static_cast<int>(converted.size());
    }

    if (len > 0)
    {
        g_wideCharStr.sizeTo(len);
        wchar_t* const out = g_wideCharStr;
        std::copy(converted.begin(), converted.end(), out);
        if (mbcsLen == -1)
            g_wideCharStr[len - 1] = '\0';
        else
            g_wideCharStr[len] = '\0';

        const intptr_t mbcsLen2 = mbcsLen ? mbcsLen : static_cast<intptr_t>(std::strlen(mbcs2Convert));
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
        g_wideCharStr.empty();
        *mstart = 0;
        *mend = 0;
    }
    return g_wideCharStr;
}

const char* wchar2char(const wchar_t* wcharStr2Convert, int lenWc, int* pLenMbcs)
{
    if (!wcharStr2Convert)
        return nullptr;

    if (lenWc == 0 || (lenWc == -1 && wcharStr2Convert[0] == 0))
    {
        g_multiByteStr.empty();
        return g_multiByteStr;
    }

    std::string converted;
    int lenMbcs = 0;

    if (lenWc == -1)
    {
        converted = npp::unicode::wideToUtf8CString(wcharStr2Convert);
        lenMbcs = static_cast<int>(converted.size()) + 1;
    }
    else if (lenWc > 0)
    {
        converted = npp::unicode::wideToUtf8(wcharStr2Convert, static_cast<std::size_t>(lenWc));
        lenMbcs = static_cast<int>(converted.size());
    }

    if (lenMbcs > 0)
    {
        g_multiByteStr.sizeTo(lenMbcs);
        char* const out = g_multiByteStr;
        std::copy(converted.begin(), converted.end(), out);
        if (lenWc == -1)
            g_multiByteStr[lenMbcs - 1] = '\0';
        else
            g_multiByteStr[lenMbcs] = '\0';
    }
    else
        g_multiByteStr.empty();

    if (pLenMbcs)
        *pLenMbcs = lenMbcs;
    return g_multiByteStr;
}

const char* wchar2char(const wchar_t* wcharStr2Convert, intptr_t* mstart, intptr_t* mend, int wcharLenIn, int* lenOut)
{
    if (!wcharStr2Convert)
        return nullptr;

    if (wcharLenIn == 0 || (wcharLenIn == -1 && wcharStr2Convert[0] == 0))
    {
        g_multiByteStr.empty();
        *mstart = 0;
        *mend = 0;
        return g_multiByteStr;
    }

    std::string converted;
    int len = 0;

    if (wcharLenIn == -1)
    {
        converted = npp::unicode::wideToUtf8CString(wcharStr2Convert);
        len = static_cast<int>(converted.size()) + 1;
    }
    else if (wcharLenIn > 0)
    {
        converted = npp::unicode::wideToUtf8(wcharStr2Convert, static_cast<std::size_t>(wcharLenIn));
        len = static_cast<int>(converted.size());
    }

    if (len > 0)
    {
        g_multiByteStr.sizeTo(len);
        char* const out = g_multiByteStr;
        std::copy(converted.begin(), converted.end(), out);
        if (wcharLenIn == -1)
            g_multiByteStr[len - 1] = '\0';
        else
            g_multiByteStr[len] = '\0';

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
        g_multiByteStr.empty();
        *mstart = 0;
        *mend = 0;
    }

    if (lenOut)
        *lenOut = len;
    return g_multiByteStr;
}

// ---------------------------------------------------------------------------

void testRoundTripsThroughMethods()
{
    bool ok = true;
    std::string observed;

    // 1. ASCII
    {
        const char* text = "Hello, Notepad++!";
        int lenWc = 0;
        const wchar_t* wide = char2wchar(text, -1, &lenWc, nullptr);
        const bool wOk = lenWc == 18 && getSizeW() == 18u &&
                         std::memcmp(wide, L"Hello, Notepad++!", 17 * sizeof(wchar_t)) == 0 &&
                         wide[17] == 0;
        ok = ok && wOk;
        observed += "ascii(lenWc=" + std::to_string(lenWc) + ",sizeW=" + std::to_string(getSizeW()) + ") ";

        int lenMbcs = 0;
        const char* back = wchar2char(wide, -1, &lenMbcs);
        const bool aOk = lenMbcs == 18 && getSizeA() == 18u &&
                         std::memcmp(back, text, 17) == 0 && back[17] == 0;
        ok = ok && aOk;
        observed += "back(lenA=" + std::to_string(lenMbcs) + ",sizeA=" + std::to_string(getSizeA()) + ")";
    }

    // 2. BMP 3-byte: U+20AC (E2 82 AC)
    {
        const char* text = "A\xE2\x82\xACZ";
        int lenWc = 0;
        const wchar_t* wide = char2wchar(text, -1, &lenWc, nullptr);
        const bool wOk = lenWc == 4 && getSizeW() == 4u &&
                         wide[0] == L'A' && wide[1] == static_cast<wchar_t>(0x20AC) &&
                         wide[2] == L'Z' && wide[3] == 0;
        ok = ok && wOk;
        observed += " euro(lenWc=" + std::to_string(lenWc) + ")";

        int lenMbcs = 0;
        const char* back = wchar2char(wide, -1, &lenMbcs);
        const bool aOk = lenMbcs == 6 && getSizeA() == 6u &&
                         std::memcmp(back, text, 5) == 0 && back[5] == 0;
        ok = ok && aOk;
        observed += " back(lenA=" + std::to_string(lenMbcs) + ")";
    }

    // 3. Astral 4-byte: U+1F600 (F0 9F 98 80), one UTF-32 unit on Linux
    {
        const char* text = "\xF0\x9F\x98\x80";
        int lenWc = 0;
        const wchar_t* wide = char2wchar(text, -1, &lenWc, nullptr);
        const bool wOk = lenWc == 2 && getSizeW() == 2u &&
                         wide[0] == static_cast<wchar_t>(0x1F600) && wide[1] == 0;
        ok = ok && wOk;
        observed += " astral(lenWc=" + std::to_string(lenWc) + ")";

        int lenMbcs = 0;
        const char* back = wchar2char(wide, -1, &lenMbcs);
        const bool aOk = lenMbcs == 5 && getSizeA() == 5u &&
                         std::memcmp(back, text, 4) == 0 && back[4] == 0;
        ok = ok && aOk;
        observed += " back(lenA=" + std::to_string(lenMbcs) + ")";
    }

    report("roundtrip_ascii_bmp_astral", ok, observed);
}

void testMinusOneVersusExplicitLength()
{
    bool ok = true;
    std::string observed;

    {
        const char* text = "ab\xC3\xB1"; // "abñ"
        int lenMinus1 = 0;
        char2wchar(text, -1, &lenMinus1, nullptr);
        const size_t sizeMinus1 = getSizeW();

        int lenExplicit = 0;
        char2wchar(text, 4, &lenExplicit, nullptr);
        const size_t sizeExplicit = getSizeW();

        const bool wOk = lenMinus1 == lenExplicit + 1 && lenMinus1 == 4 &&
                         sizeMinus1 == 4u && sizeExplicit == 3u;
        ok = ok && wOk;
        observed = "wide: -1=" + std::to_string(lenMinus1) + "(sizeW=" + std::to_string(sizeMinus1) +
                   ") explicit=" + std::to_string(lenExplicit) + "(sizeW=" + std::to_string(sizeExplicit) + ")";
    }

    {
        const wchar_t* text = L"ab\xF1"; // "abñ", UTF-32 units
        int lenMinus1 = 0;
        wchar2char(text, -1, &lenMinus1);
        const size_t sizeMinus1 = getSizeA();

        int lenExplicit = 0;
        wchar2char(text, 3, &lenExplicit);
        const size_t sizeExplicit = getSizeA();

        const bool aOk = lenMinus1 == lenExplicit + 1 && lenMinus1 == 5 && lenExplicit == 4 &&
                         sizeMinus1 == 5u && sizeExplicit == 4u;
        ok = ok && aOk;
        observed += "; mbcs: -1=" + std::to_string(lenMinus1) + "(sizeA=" + std::to_string(sizeMinus1) +
                    ") explicit=" + std::to_string(lenExplicit) + "(sizeA=" + std::to_string(sizeExplicit) + ")";
    }

    report("minus1_vs_explicit_length", ok, observed);
}

void testBytesNotProcessed()
{
    bool ok = true;
    std::string observed;

    {
        // "ab" + a cut 4-byte character (3 of its 4 bytes): the 3 unprocessed
        // bytes are NOT converted (Windows converts only lenMbcs - 3 bytes too),
        // so the converted text is exactly "ab".
        const char* text = "ab\xF0\x9F\x98";
        int lenWc = 0;
        int notProcessed = -1;
        const wchar_t* wide = char2wchar(text, 5, &lenWc, &notProcessed);
        const bool ok1 = lenWc == 2 && notProcessed == 3 && getSizeW() == 2u &&
                         wide[0] == L'a' && wide[1] == L'b' && wide[2] == 0 &&
                         wide[3] == 0; // the slot after _dataLen is zeroed too
        ok = ok && ok1;
        observed = "cut(lenWc=" + std::to_string(lenWc) + ",notProcessed=" + std::to_string(notProcessed) + ") ";
    }

    {
        // A complete buffer reports 0.
        const char* text = "ab\xC3\xB1";
        int lenWc = 0;
        int notProcessed = -1;
        char2wchar(text, 4, &lenWc, &notProcessed);
        const bool ok2 = lenWc == 3 && notProcessed == 0;
        ok = ok && ok2;
        observed += "complete(notProcessed=" + std::to_string(notProcessed) + ") ";
    }

    {
        // The whole buffer is one incomplete character: never report
        // notProcessed == lenMbcs (progress guarantee). Windows converts it with
        // the default (replacement) behaviour; the portable branch decodes the
        // truncated F0 9F 98 sequence as ONE U+FFFD (one maximal subpart). For an
        // explicit length lenWc counts converted units only; the NUL goes to the
        // extra slot [lenWc], which sizeTo() zero-initialised.
        const char* text = "\xF0\x9F\x98";
        int lenWc = 0;
        int notProcessed = -1;
        const wchar_t* wide = char2wchar(text, 3, &lenWc, &notProcessed);
        const bool ok3 = notProcessed == 0 && notProcessed < 3 && lenWc == 1 &&
                         getSizeW() == 1u &&
                         wide[0] == static_cast<wchar_t>(0xFFFD) && wide[1] == 0;
        ok = ok && ok3;
        observed += "all-cut(lenWc=" + std::to_string(lenWc) + ",notProcessed=" + std::to_string(notProcessed) + ",FFFD)";
    }

    report("bytes_not_processed", ok, observed);
}

void testOffsetMapping()
{
    // "a" + U+00F1 (2 bytes) + U+20AC (3 bytes) + U+1F600 (4 bytes)
    const std::string utf8 = std::string("a") + "\xC3\xB1" + "\xE2\x82\xAC" + "\xF0\x9F\x98\x80";
    const std::wstring wide = npp::unicode::utf8ToWide(utf8); // 4 units: a, F1, 20AC, 1F600

    bool ok = true;
    std::string observed;

    // Method 2: byte offsets -> wide offsets. Only offsets INSIDE the buffer
    // are mapped: the guard is *mstart < mbcsLen2, so the full length itself
    // (10) is rejected and the offsets are left untouched.
    {
        const std::size_t byteOffsets[4] = { 0, 1, 3, 6 };
        const intptr_t expectedWide[4] = { 0, 1, 2, 3 };
        for (int i = 0; i < 4; ++i)
        {
            intptr_t start = byteOffsets[i];
            intptr_t end = byteOffsets[i];
            char2wchar(utf8.data(), &start, &end, static_cast<int>(utf8.size()));
            const bool got = start == expectedWide[i] && end == expectedWide[i];
            observed += std::to_string(byteOffsets[i]) + "->" + std::to_string(start) + " ";
            if (!got)
                ok = false;
        }
    }

    // Offsets AT the full length fail the guard and stay untouched (10, 10).
    {
        intptr_t start = static_cast<intptr_t>(utf8.size());
        intptr_t end = start;
        char2wchar(utf8.data(), &start, &end, static_cast<int>(utf8.size()));
        const bool untouched = start == static_cast<intptr_t>(utf8.size()) && end == start;
        ok = ok && untouched;
        observed += "; m2_at_end(untouched)";
    }

    // mend at the exact end is ACCEPTED by method 2 (its <= guard).
    {
        intptr_t start = 0;
        intptr_t end = static_cast<intptr_t>(utf8.size());
        char2wchar(utf8.data(), &start, &end, static_cast<int>(utf8.size()));
        const bool accepted = !(start == 0 && end == 0);
        ok = ok && accepted;
        observed += "; m2_end_accept(" + std::to_string(start) + "," + std::to_string(end) + ")";
    }

    // Method 4: wide offsets -> byte offsets.
    {
        const std::size_t unitOffsets[4] = { 0, 1, 2, 3 };
        const intptr_t expectedBytes[4] = { 0, 1, 3, 6 };
        for (int i = 0; i < 4; ++i)
        {
            int lenOut = 0;
            intptr_t start = unitOffsets[i];
            intptr_t end = unitOffsets[i];
            wchar2char(wide.data(), &start, &end, static_cast<int>(wide.size()), &lenOut);
            const bool got = start == expectedBytes[i] && end == expectedBytes[i];
            observed += std::to_string(unitOffsets[i]) + "->" + std::to_string(start) + " ";
            if (!got)
                ok = false;
        }
    }

    // mend at the exact end is REJECTED by method 4 (its < guard): the guard
    // fails, so the offsets are left untouched (NOT reset to 0).
    {
        intptr_t start = 1;
        intptr_t end = static_cast<intptr_t>(wide.size());
        int lenOut = 0;
        wchar2char(wide.data(), &start, &end, static_cast<int>(wide.size()), &lenOut);
        const bool rejected = start == 1 && end == static_cast<intptr_t>(wide.size());
        ok = ok && rejected;
        observed += "; m4_end_reject(untouched)";
    }

    report("offset_mapping_asymmetry", ok, observed);
}

void testResetRule()
{
    bool ok = true;
    std::string observed;

    // The REAL reset rule: an offset that passes the guard but maps to len or
    // beyond resets both to 0. On Linux this happens for a MID-CHARACTER byte
    // offset: the cut character decodes to one U+FFFD, which counts exactly
    // like the whole character, so the mapped offset reaches len.
    {
        // "a" + U+00F1 (2 bytes), explicit length 3 -> len = 2 units.
        const char* text = "a\xC3\xB1";
        intptr_t start = 2; // inside the 2-byte sequence of U+00F1
        intptr_t end = 2;
        char2wchar(text, &start, &end, 3);
        const bool reset = start == 0 && end == 0;
        ok = ok && reset;
        observed = "m2_midchar(0,0)=" + std::string(reset ? "yes" : "no") + " ";
    }

    // Offsets beyond the string FAIL method 2's guard (*mstart < mbcsLen2 &&
    // *mend <= mbcsLen2), so they are left untouched -- the reset rule never
    // sees them.
    {
        intptr_t start = 2;
        intptr_t end = 7; // one past the end
        char2wchar("abcdef", &start, &end, 6);
        const bool untouched = start == 2 && end == 7;
        ok = ok && untouched;
        observed += "m2_beyond(untouched)=" + std::string(untouched ? "yes" : "no") + " ";
    }

    // Method 4: on Linux (UTF-32 wchar_t) every code unit is a whole character,
    // so an in-range offset always maps strictly below len and the reset branch
    // is unreachable from UTF-32 input (on Windows it fires for offsets between
    // the two halves of a surrogate pair). In-range offsets map; offsets at the
    // strict < boundary fail the guard and stay untouched.
    {
        intptr_t start = 3;
        intptr_t end = 3;
        wchar2char(L"abcdef", &start, &end, 6, nullptr);
        const bool mapped = start == 3 && end == 3;
        ok = ok && mapped;
        observed += "m4_in_range(mapped)=" + std::string(mapped ? "yes" : "no") + " ";

        intptr_t start2 = 6;
        intptr_t end2 = 6;
        wchar2char(L"abcdef", &start2, &end2, 6, nullptr);
        const bool untouched = start2 == 6 && end2 == 6;
        ok = ok && untouched;
        observed += "m4_at_end(untouched)=" + std::string(untouched ? "yes" : "no");
    }

    report("reset_rule", ok, observed);
}

void testEmptyAndNull()
{
    bool ok = true;
    std::string observed;

    // Method 1.
    {
        const wchar_t* nullIn = char2wchar(nullptr, -1, nullptr, nullptr);
        const bool okNull = nullIn == nullptr;
        const wchar_t* emptyLen = char2wchar("x", 0, nullptr, nullptr);
        const wchar_t* emptyTerm = char2wchar("", -1, nullptr, nullptr);
        const bool okEmpty = getSizeW() == 0u && emptyLen[0] == 0 && emptyTerm[0] == 0;
        ok = ok && okNull && okEmpty;
        observed += "m1(null,empty:sizeW=" + std::to_string(getSizeW()) + ") ";
    }

    // Method 2.
    {
        intptr_t start = 3;
        intptr_t end = 3;
        const wchar_t* nullIn = char2wchar(nullptr, &start, &end, -1);
        const bool okNull = nullIn == nullptr && start == 3 && end == 3;
        const wchar_t* emptyLen0 = char2wchar("abc", &start, &end, 0);
        const bool okEmpty = start == 0 && end == 0 && getSizeW() == 0u && emptyLen0[0] == 0;
        const wchar_t* emptyTerm = char2wchar("", &start, &end, -1);
        const bool okTerm = start == 0 && end == 0 && emptyTerm[0] == 0;
        ok = ok && okNull && okEmpty && okTerm;
        observed += "m2(null+untouched,empty-reset) ";
    }

    // Method 3.
    {
        const char* nullIn = wchar2char(nullptr, -1, nullptr);
        const bool okNull = nullIn == nullptr;
        const char* emptyLen = wchar2char(L"x", 0, nullptr);
        const char* emptyTerm = wchar2char(L"", -1, nullptr);
        const bool okEmpty = getSizeA() == 0u && emptyLen[0] == 0 && emptyTerm[0] == 0;
        ok = ok && okNull && okEmpty;
        observed += "m3(null,empty:sizeA=" + std::to_string(getSizeA()) + ") ";
    }

    // Method 4.
    {
        intptr_t start = 3;
        intptr_t end = 3;
        const char* nullIn = wchar2char(nullptr, &start, &end, -1, nullptr);
        const bool okNull = nullIn == nullptr && start == 3 && end == 3;
        const char* emptyLen0 = wchar2char(L"abc", &start, &end, 0, nullptr);
        const bool okEmpty = start == 0 && end == 0 && getSizeA() == 0u && emptyLen0[0] == 0;
        const char* emptyTerm = wchar2char(L"", &start, &end, -1, nullptr);
        const bool okTerm = start == 0 && end == 0 && emptyTerm[0] == 0;
        ok = ok && okNull && okEmpty && okTerm;
        observed += "m4(null+untouched,empty-reset)";
    }

    report("empty_and_null", ok, observed);
}

void testInvalidUtf8()
{
    bool ok = true;
    std::string observed;

    // Invalid bytes inside the text: U+FFFD replacement, no crash.
    {
        const char* text = "a\x80" "b"; // lone continuation byte between valid bytes
        int lenWc = 0;
        const wchar_t* wide = char2wchar(text, -1, &lenWc, nullptr);
        const bool okWide = lenWc == 4 && getSizeW() == 4u &&
                            wide[0] == L'a' && wide[1] == static_cast<wchar_t>(0xFFFD) &&
                            wide[2] == L'b' && wide[3] == 0;
        ok = ok && okWide;
        observed = "in-text(units=" + std::to_string(lenWc) + ") ";
    }

    // Same through the explicit-length path.
    {
        const char* text = "a\x80" "b";
        int lenWc = 0;
        int notProcessed = -1;
        const wchar_t* wide = char2wchar(text, 3, &lenWc, &notProcessed);
        const bool okExplicit = lenWc == 3 && notProcessed == 0 &&
                                wide[0] == L'a' && wide[1] == static_cast<wchar_t>(0xFFFD) &&
                                wide[2] == L'b';
        ok = ok && okExplicit;
        observed += "explicit(units=" + std::to_string(lenWc) + ") ";
    }

    // Invalid bytes inside, wide -> UTF-8 direction (UTF-32 input).
    {
        const std::wstring text = std::wstring(1, static_cast<wchar_t>(0x110000)) +
                                  std::wstring(1, static_cast<wchar_t>(0xD800)) + L"x";
        int lenMbcs = 0;
        const char* mbcs = wchar2char(text.data(), -1, &lenMbcs);
        // Two U+FFFD (EF BF BD each) plus 'x' plus terminator.
        const bool okWide = lenMbcs == 8 && getSizeA() == 8u &&
                            std::memcmp(mbcs, "\xEF\xBF\xBD\xEF\xBF\xBDx", 7) == 0 && mbcs[7] == 0;
        ok = ok && okWide;
        observed += "mbcs-invalid(len=" + std::to_string(lenMbcs) + ")";
    }

    report("invalid_input_replacement", ok, observed);
}

}  // namespace

int main()
{
    std::printf("t_converters: portable WcharMbcsConvertor method shapes (sizeof(wchar_t)=%u, wide=%s)\n",
                static_cast<unsigned>(sizeof(wchar_t)),
                npp::unicode::wideIsUtf32 ? "UTF-32" : "UTF-16");
    std::printf("(standalone harness: tests the logic shape and the npp::unicode primitives,\n");
    std::printf(" not the real Common.h class -- see the honesty note at the top of the file)\n\n");

    testRoundTripsThroughMethods();
    testMinusOneVersusExplicitLength();
    testBytesNotProcessed();
    testOffsetMapping();
    testResetRule();
    testEmptyAndNull();
    testInvalidUtf8();

    std::printf("\n%d case(s), %d failure(s)\n", g_caseCount, g_failureCount);
    return g_failureCount == 0 ? 0 : 1;
}
