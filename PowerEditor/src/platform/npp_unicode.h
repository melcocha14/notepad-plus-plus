// npp_unicode.h - portable UTF-8 <-> wide-string conversion for the Notepad++ Linux port.
//
// Part of the platform seam described in port/PORT-PLAN.md (phase P1, decision D6).
//
// This header is deliberately self-contained:
//   * it includes no Windows header and no other Notepad++ header, so the module
//     compiles and unit-tests on its own (port/tests/t_unicode.cpp);
//   * it depends on nothing but the C++ standard library.
//
// Wide-string semantics (decision D6)
// -----------------------------------
// `wchar_t` is 4 bytes on Linux (so a `std::wstring` is a sequence of UTF-32 code
// points) and 2 bytes on Windows (UTF-16 code units). The conversion code below is
// written once and is correct for both; the only platform-dependent decision is the
// single `if constexpr (sizeof(wchar_t) == 2)` branch that combines/splits UTF-16
// surrogate pairs.
//
// Length semantics
// ----------------
// Every entry point takes an explicit length. Lengths are always *code units* of the
// source, never characters:
//   * `utf8ToWide(p, n)` converts exactly `n` **bytes** of UTF-8;
//   * `wideToUtf8(p, n)` converts exactly `n` **wide code units** (on Windows one
//     astral character is two code units, on Linux it is one);
//   * embedded NUL bytes / NUL code units are ordinary data and are preserved.
// Nothing in this module is NUL-terminated by contract; the `...CString` overloads
// exist for the C-string call sites and stop at the first NUL.
//
// Replacement policy for ill-formed input
// ---------------------------------------
// Ill-formed UTF-8 is never an error and never reads out of bounds: it is replaced,
// one U+FFFD (REPLACEMENT CHARACTER) per ill-formed subsequence, following the
// maximal-subpart practice of W3C/WHATWG (what Python, ICU, browsers and Go do). A
// subsequence is
//   * a byte that cannot start a well-formed sequence (0x80..0xC1, 0xF5..0xFF):
//     one such byte is one subsequence;
//   * a lead byte (0xC2..0xF4) whose continuation bytes are missing because the
//     buffer ends or a non-continuation byte follows: the lead byte plus the
//     continuation bytes actually present are one subsequence;
//   * a lead byte whose complete sequence decodes to an overlong value, an encoded
//     surrogate or something above U+10FFFF: only the lead byte is a subsequence,
//     and every continuation byte after it is one on its own. So `E0 80 80` yields
//     three U+FFFD and `F4 90 80 80` yields four, matching conforming decoders;
//     consuming the whole sequence instead would diverge from all of them.
//
// The same policy is applied in the wide -> UTF-8 direction: an unpaired surrogate
// (UTF-16) or a value above U+10FFFF (UTF-32) becomes one U+FFFD.
//
// `tryUtf8ToWide()` is the strict variant: it reports ill-formed input instead of
// replacing it. `utf8ToWidePartial()` is the "don't process a character that was cut
// in half at the end of the buffer" variant used by the file loader.

#pragma once

#include <cstddef>
#include <string>

namespace npp {
namespace unicode {

// U+FFFD REPLACEMENT CHARACTER, the substitute for every ill-formed subsequence.
inline constexpr char32_t replacementCharacter = 0xFFFD;

// The highest code point Unicode defines.
inline constexpr char32_t maxCodePoint = 0x10FFFF;

// True when the platform's `wchar_t` holds a whole code point (UTF-32, Linux).
inline constexpr bool wideIsUtf32 = (sizeof(wchar_t) == 4);

// True when the platform's `wchar_t` holds a UTF-16 code unit (Windows).
inline constexpr bool wideIsUtf16 = (sizeof(wchar_t) == 2);

static_assert(wideIsUtf32 || wideIsUtf16,
              "npp::unicode supports 2-byte (UTF-16) and 4-byte (UTF-32) wchar_t only");

// --- UTF-8 -> wide ---------------------------------------------------------

// Converts exactly `byteLength` bytes of UTF-8. Ill-formed subsequences are
// replaced by U+FFFD (see the policy above). A null pointer converts to an empty
// string, `byteLength` may be 0.
std::wstring utf8ToWide(const char* utf8, std::size_t byteLength);

// Same, taking the length from the string itself.
std::wstring utf8ToWide(const std::string& utf8);

// Converts a NUL-terminated UTF-8 string. The terminator is not part of the result.
std::wstring utf8ToWideCString(const char* utf8);

// Strict conversion: converts nothing and returns false if the input is not
// well-formed UTF-8. `out` is left untouched when the function returns false.
bool tryUtf8ToWide(const char* utf8, std::size_t byteLength, std::wstring& out);

// Converts as much as possible and leaves a trailing *incomplete* sequence
// (a multi-byte character that was cut in half at the end of the buffer)
// unconverted. The number of bytes left unprocessed is stored in
// `bytesNotProcessed` when that pointer is not null.
std::wstring utf8ToWidePartial(const char* utf8, std::size_t byteLength,
                                std::size_t* bytesNotProcessed = nullptr);

// --- wide -> UTF-8 ---------------------------------------------------------

// Converts exactly `codeUnitCount` wide code units. On a UTF-16 platform a
// surrogate pair is one character stored as two code units; on a UTF-32 platform
// one code unit is one character.
std::string wideToUtf8(const wchar_t* wide, std::size_t codeUnitCount);

// Same, taking the length from the string itself.
std::string wideToUtf8(const std::wstring& wide);

// Converts a NUL-terminated wide string. The terminator is not part of the result.
std::string wideToUtf8CString(const wchar_t* wide);

// --- helpers ---------------------------------------------------------------

// Number of wide code units the first `byteOffset` bytes of UTF-8 produce.
// This is the offset mapping the `char2wchar(..., intptr_t* mstart, intptr_t* mend, ...)`
// overload of WcharMbcsConvertor needs. `byteOffset` may point into the middle of a
// multi-byte character: the cut character is counted as the U+FFFD it decodes to,
// exactly like the Win32 call the overload uses.
std::size_t utf8OffsetToWideOffset(const char* utf8, std::size_t byteLength, std::size_t byteOffset);

// Number of UTF-8 bytes the first `codeUnitOffset` wide code units produce.
// This is the offset mapping the `wchar2char(..., intptr_t* mstart, intptr_t* mend, ...)`
// overload of WcharMbcsConvertor needs. `codeUnitOffset` may point between the two
// halves of a UTF-16 surrogate pair: the unpaired surrogate is counted as the
// 3-byte U+FFFD it encodes to.
std::size_t wideOffsetToUtf8Offset(const wchar_t* wide, std::size_t codeUnitCount, std::size_t codeUnitOffset);

// True if the buffer holds well-formed UTF-8 (no replacement needed).
bool isValidUtf8(const char* utf8, std::size_t byteLength);

// Length in bytes of the UTF-8 sequence introduced by `leadByte`
// (1 for ASCII, 2, 3 or 4 for a lead byte), 0 if the byte cannot start a
// well-formed sequence.
std::size_t utf8SequenceLength(unsigned char leadByte);

// Number of bytes the UTF-8 encoding of `codePoint` needs.
// 0 if `codePoint` is not a valid Unicode scalar value.
std::size_t utf8EncodedLength(char32_t codePoint);

}  // namespace unicode
}  // namespace npp
