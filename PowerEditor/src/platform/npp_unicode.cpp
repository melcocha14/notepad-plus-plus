// npp_unicode.cpp - portable UTF-8 <-> wide-string conversion for the Notepad++ Linux port.
//
// See npp_unicode.h for the contract, the length semantics and the replacement
// policy. This file has no dependency on Windows or on the rest of Notepad++.

#include "npp_unicode.h"

#include <cstdint>
#include <cstring>
#include <cwchar>

namespace npp {
namespace unicode {

namespace {

constexpr char32_t kSurrogateFirst = 0xD800;
constexpr char32_t kSurrogateLast = 0xDFFF;

inline bool isContinuationByte(unsigned char byte) noexcept
{
    return (byte & 0xC0u) == 0x80u;
}

inline bool isHighSurrogate(char32_t codePoint) noexcept
{
    return codePoint >= 0xD800 && codePoint <= 0xDBFF;
}

inline bool isLowSurrogate(char32_t codePoint) noexcept
{
    return codePoint >= 0xDC00 && codePoint <= 0xDFFF;
}

inline bool isSurrogate(char32_t codePoint) noexcept
{
    return codePoint >= kSurrogateFirst && codePoint <= kSurrogateLast;
}

// Length of the UTF-8 sequence introduced by `lead`, 0 if it cannot start one.
int expectedSequenceLength(unsigned char lead) noexcept
{
    if (lead < 0x80u)
        return 1;
    if (lead >= 0xC2u && lead <= 0xDFu)
        return 2;
    if (lead >= 0xE0u && lead <= 0xEFu)
        return 3;
    if (lead >= 0xF0u && lead <= 0xF4u)
        return 4;
    // 0x80..0xC1 (continuation byte or overlong 2-byte lead) and 0xF5..0xFF
    // (lead byte beyond U+10FFFF) can never start a well-formed sequence.
    return 0;
}

// Smallest code point that may legally be encoded with `length` bytes.
char32_t minimumCodePoint(int length) noexcept
{
    switch (length)
    {
        case 1: return 0x00;
        case 2: return 0x80;
        case 3: return 0x800;
        default: return 0x10000;
    }
}

// Appends the UTF-8 encoding of `codePoint` (a valid scalar value) to `out`.
void appendCodePoint(std::string& out, char32_t codePoint) noexcept
{
    if (codePoint < 0x80u)
    {
        out.push_back(static_cast<char>(codePoint));
    }
    else if (codePoint < 0x800u)
    {
        out.push_back(static_cast<char>(0xC0u | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80u | (codePoint & 0x3Fu)));
    }
    else if (codePoint < 0x10000u)
    {
        out.push_back(static_cast<char>(0xE0u | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80u | ((codePoint >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (codePoint & 0x3Fu)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0u | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80u | ((codePoint >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((codePoint >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (codePoint & 0x3Fu)));
    }
}

// How the decoder treats ill-formed input.
enum class DecodeMode
{
    replace,  // ill-formed subsequences become U+FFFD
    strict,   // ill-formed input aborts the conversion
    partial   // a trailing incomplete sequence is left unconverted
};

struct DecodeResult
{
    std::wstring wide;
    bool valid = true;                        // false once an ill-formed byte was seen
    std::size_t bytesNotProcessed = 0;        // trailing incomplete sequence (partial mode)
    std::size_t errorOffset = 0;              // offset of the first ill-formed byte (strict mode)
};

void appendWideUnit(std::wstring& out, char32_t codePoint) noexcept
{
    if constexpr (wideIsUtf32)
    {
        out.push_back(static_cast<wchar_t>(codePoint));
    }
    else
    {
        // UTF-16: a code point above U+FFFF needs a surrogate pair. Every code
        // point reaching this function is a valid scalar value, so the pair is
        // always well formed.
        if (codePoint < 0x10000u)
        {
            out.push_back(static_cast<wchar_t>(codePoint));
        }
        else
        {
            const char32_t rest = codePoint - 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u + (rest >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00u + (rest & 0x3FFu)));
        }
    }
}

DecodeResult decodeUtf8(const char* utf8, std::size_t byteLength, DecodeMode mode)
{
    DecodeResult result;

    if (utf8 == nullptr)
        return result;

    const unsigned char* data = reinterpret_cast<const unsigned char*>(utf8);
    std::size_t pos = 0;

    while (pos < byteLength)
    {
        const unsigned char lead = data[pos];
        const int expected = expectedSequenceLength(lead);

        if (expected == 0)
        {
            // A byte that cannot start a well-formed sequence: one U+FFFD for it.
            if (mode == DecodeMode::strict)
            {
                result.valid = false;
                result.errorOffset = pos;
                return result;
            }
            result.valid = false;
            appendWideUnit(result.wide, replacementCharacter);
            ++pos;
            continue;
        }

        if (expected == 1)
        {
            appendWideUnit(result.wide, static_cast<char32_t>(lead));
            ++pos;
            continue;
        }

        // Collect the continuation bytes that are really there (at most expected - 1).
        const std::size_t needed = static_cast<std::size_t>(expected - 1);
        std::size_t available = 0;
        while (available < needed && pos + 1 + available < byteLength &&
               isContinuationByte(data[pos + 1 + available]))
        {
            ++available;
        }

        if (available == needed)
        {
            // The sequence has its expected shape: decode it and check the value.
            char32_t codePoint = 0;
            switch (expected)
            {
                case 2: codePoint = static_cast<char32_t>(lead & 0x1Fu); break;
                case 3: codePoint = static_cast<char32_t>(lead & 0x0Fu); break;
                default: codePoint = static_cast<char32_t>(lead & 0x07u); break;
            }
            for (std::size_t i = 0; i < needed; ++i)
                codePoint = (codePoint << 6) | static_cast<char32_t>(data[pos + 1 + i] & 0x3Fu);

            const bool wellFormed = codePoint >= minimumCodePoint(expected) &&
                                    codePoint <= maxCodePoint &&
                                    !isSurrogate(codePoint);
            if (wellFormed)
            {
                appendWideUnit(result.wide, codePoint);
                pos += static_cast<std::size_t>(expected);
                continue;
            }

            // Overlong encoding, encoded surrogate or a value beyond U+10FFFF.
            // Maximal-subpart practice (W3C/WHATWG, as implemented by Python, ICU,
            // browsers and Go): only the lead byte is a maximal subpart here, so it is
            // one ill-formed subsequence by itself and the continuation bytes that
            // follow are each ill-formed on their own too. Consuming the whole sequence
            // would swallow them into a single U+FFFD and diverge from every conforming
            // decoder, so exactly one byte is consumed.
            if (mode == DecodeMode::strict)
            {
                result.valid = false;
                result.errorOffset = pos;
                return result;
            }
            result.valid = false;
            appendWideUnit(result.wide, replacementCharacter);
            ++pos;
            continue;
        }

        // The sequence is incomplete. Either the buffer ends here, or a byte that
        // is not a continuation byte follows.
        if (pos + 1 + available == byteLength)
        {
            // Truncated at the end of the buffer.
            if (mode == DecodeMode::strict)
            {
                result.valid = false;
                result.errorOffset = pos;
                return result;
            }
            if (mode == DecodeMode::partial)
            {
                // The character was cut in half: leave it for the next round.
                result.bytesNotProcessed = byteLength - pos;
                return result;
            }
            result.valid = false;
            appendWideUnit(result.wide, replacementCharacter);
            pos = byteLength;
            continue;
        }

        // A byte that is not a continuation byte follows: the ill-formed
        // subsequence is the lead byte plus the continuation bytes collected so far.
        if (mode == DecodeMode::strict)
        {
            result.valid = false;
            result.errorOffset = pos;
            return result;
        }
        result.valid = false;
        appendWideUnit(result.wide, replacementCharacter);
        pos += 1 + available;
    }

    return result;
}

}  // namespace

std::wstring utf8ToWide(const char* utf8, std::size_t byteLength)
{
    return decodeUtf8(utf8, byteLength, DecodeMode::replace).wide;
}

std::wstring utf8ToWide(const std::string& utf8)
{
    return utf8ToWide(utf8.data(), utf8.size());
}

std::wstring utf8ToWideCString(const char* utf8)
{
    if (utf8 == nullptr)
        return std::wstring();
    return utf8ToWide(utf8, std::strlen(utf8));
}

bool tryUtf8ToWide(const char* utf8, std::size_t byteLength, std::wstring& out)
{
    const DecodeResult result = decodeUtf8(utf8, byteLength, DecodeMode::strict);
    if (!result.valid)
        return false;
    out = result.wide;
    return true;
}

std::wstring utf8ToWidePartial(const char* utf8, std::size_t byteLength,
                                std::size_t* bytesNotProcessed)
{
    const DecodeResult result = decodeUtf8(utf8, byteLength, DecodeMode::partial);
    if (bytesNotProcessed != nullptr)
        *bytesNotProcessed = result.bytesNotProcessed;
    return result.wide;
}

std::string wideToUtf8(const wchar_t* wide, std::size_t codeUnitCount)
{
    std::string out;
    if (wide == nullptr)
        return out;

    out.reserve(codeUnitCount);

    std::size_t i = 0;
    while (i < codeUnitCount)
    {
        const char32_t unit = static_cast<char32_t>(static_cast<std::uint32_t>(wide[i]));

        if constexpr (wideIsUtf16)
        {
            if (isHighSurrogate(unit))
            {
                if (i + 1 < codeUnitCount)
                {
                    const char32_t next = static_cast<char32_t>(static_cast<std::uint32_t>(wide[i + 1]));
                    if (isLowSurrogate(next))
                    {
                        const char32_t codePoint =
                            0x10000u + ((unit - 0xD800u) << 10) + (next - 0xDC00u);
                        appendCodePoint(out, codePoint);
                        i += 2;
                        continue;
                    }
                }
                // Unpaired high surrogate.
                appendCodePoint(out, replacementCharacter);
                ++i;
                continue;
            }

            if (isLowSurrogate(unit))
            {
                // Unpaired low surrogate.
                appendCodePoint(out, replacementCharacter);
                ++i;
                continue;
            }
        }
        else
        {
            if (unit > maxCodePoint || isSurrogate(unit))
            {
                // Not a Unicode scalar value.
                appendCodePoint(out, replacementCharacter);
                ++i;
                continue;
            }
        }

        appendCodePoint(out, unit);
        ++i;
    }

    return out;
}

std::string wideToUtf8(const std::wstring& wide)
{
    return wideToUtf8(wide.data(), wide.size());
}

std::string wideToUtf8CString(const wchar_t* wide)
{
    if (wide == nullptr)
        return std::string();
    return wideToUtf8(wide, std::wcslen(wide));
}

std::size_t utf8OffsetToWideOffset(const char* utf8, std::size_t byteLength, std::size_t byteOffset)
{
    if (byteOffset > byteLength)
        byteOffset = byteLength;
    return utf8ToWide(utf8, byteOffset).size();
}

std::size_t wideOffsetToUtf8Offset(const wchar_t* wide, std::size_t codeUnitCount, std::size_t codeUnitOffset)
{
    if (codeUnitOffset > codeUnitCount)
        codeUnitOffset = codeUnitCount;
    return wideToUtf8(wide, codeUnitOffset).size();
}

bool isValidUtf8(const char* utf8, std::size_t byteLength)
{
    return decodeUtf8(utf8, byteLength, DecodeMode::strict).valid;
}

std::size_t utf8SequenceLength(unsigned char leadByte)
{
    return static_cast<std::size_t>(expectedSequenceLength(leadByte));
}

std::size_t utf8EncodedLength(char32_t codePoint)
{
    if (codePoint > maxCodePoint || isSurrogate(codePoint))
        return 0;
    if (codePoint < 0x80u)
        return 1;
    if (codePoint < 0x800u)
        return 2;
    if (codePoint < 0x10000u)
        return 3;
    return 4;
}

}  // namespace unicode
}  // namespace npp
