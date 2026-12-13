// t_unicode.cpp - unit tests for the portable UTF-8 <-> wide converter.
//
// Companion of PowerEditor/src/platform/npp_unicode.{h,cpp} (port/PORT-PLAN.md,
// phase P1, decision D6). The test binary is standalone: it includes nothing but
// the converter header and the C++ standard library.
//
// Build and run: see port/tests/README.md (`make test`).
//
// Every case prints PASS/FAIL with the observed values; the process exits with 1
// if any case failed.

#include "npp_unicode.h"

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
        std::printf("PASS  %-26s %s\n", name, observed.c_str());
    }
    else
    {
        ++g_failureCount;
        std::printf("FAIL  %-26s %s\n", name, observed.c_str());
    }
}

// "41 00 F1" - the bytes of a buffer, hex, space separated.
std::string hexBytes(const std::string& bytes)
{
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        if (i != 0)
            out += ' ';
        char buffer[4] = { 0, 0, 0, 0 };
        std::snprintf(buffer, sizeof(buffer), "%02X",
                      static_cast<unsigned>(static_cast<unsigned char>(bytes[i])));
        out += buffer;
    }
    return out.empty() ? std::string("<empty>") : out;
}

// "0041 00F1" - the code units of a wide string, hex, space separated.
std::string hexWide(const std::wstring& wide)
{
    std::string out;
    for (std::size_t i = 0; i < wide.size(); ++i)
    {
        if (i != 0)
            out += ' ';
        char buffer[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        std::snprintf(buffer, sizeof(buffer), "%04X",
                      static_cast<unsigned>(static_cast<std::uint32_t>(wide[i])));
        out += buffer;
    }
    return out.empty() ? std::string("<empty>") : out;
}

bool isSurrogateUnit(char32_t unit)
{
    return unit >= 0xD800 && unit <= 0xDFFF;
}

// ---------------------------------------------------------------------------

void testAsciiRoundTrip()
{
    const std::string ascii = "Hello, Notepad++!\n\tASCII only: ~!@#$%^&*()_+{}|:\"<>?";
    const std::wstring wide = npp::unicode::utf8ToWide(ascii);
    const std::string back = npp::unicode::wideToUtf8(wide);

    const bool ok = wide.size() == ascii.size() && back == ascii;
    report("ascii_round_trip", ok,
           "chars=" + std::to_string(ascii.size()) +
               " wide_units=" + std::to_string(wide.size()) +
               " bytes_back=" + std::to_string(back.size()) +
               " equal=" + (back == ascii ? "yes" : "no"));
}

void testBmpRoundTrip()
{
    // "A" + U+00F1 (2-byte UTF-8: C3 B1) + U+20AC (3-byte UTF-8: E2 82 AC) + "Z"
    const std::string utf8 = std::string("A") + "\xC3\xB1" + "\xE2\x82\xAC" + "Z";
    const std::wstring wide = npp::unicode::utf8ToWide(utf8);
    const std::string back = npp::unicode::wideToUtf8(wide);

    const bool ok = wide.size() == 4 &&
                    wide[1] == static_cast<wchar_t>(0x00F1) &&
                    wide[2] == static_cast<wchar_t>(0x20AC) &&
                    back == utf8;
    report("bmp_round_trip", ok,
           "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "] back=[" + hexBytes(back) + "]");
}

void testAstralPlane()
{
    // U+1F600 GRINNING FACE, encoded with 4 bytes in UTF-8.
    const std::string utf8 = "\xF0\x9F\x98\x80";
    const std::wstring wide = npp::unicode::utf8ToWide(utf8);
    const std::string back = npp::unicode::wideToUtf8(wide);

    bool ok = back == utf8;

    if constexpr (npp::unicode::wideIsUtf32)
    {
        // Linux: wchar_t is UTF-32, the character must be ONE code unit and must
        // NOT be split into surrogate halves.
        ok = ok && wide.size() == 1 && wide[0] == static_cast<wchar_t>(0x1F600);
        const bool noSurrogates = wide.size() == 1 && !isSurrogateUnit(static_cast<char32_t>(wide[0]));
        report("astral_not_split", noSurrogates,
               "sizeof(wchar_t)=" + std::to_string(sizeof(wchar_t)) +
                   " wide=[" + hexWide(wide) + "] units=" + std::to_string(wide.size()));
    }
    else
    {
        // Windows: wchar_t is UTF-16, the character is a surrogate pair.
        ok = ok && wide.size() == 2 &&
             wide[0] == static_cast<wchar_t>(0xD83D) && wide[1] == static_cast<wchar_t>(0xDE00);
    }

    report("astral_round_trip", ok,
           "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "] back=[" + hexBytes(back) + "]");
}

void testInvalidUtf8()
{
    // 1. A lone continuation byte: one U+FFFD.
    {
        const std::string utf8 = "\x80";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide.size() == 1 && wide[0] == static_cast<wchar_t>(0xFFFD);
        report("invalid_lone_continuation", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 2. A truncated 4-byte sequence: the whole tail is one U+FFFD.
    {
        const std::string utf8 = "\xF0\x9F\x98";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide.size() == 1 && wide[0] == static_cast<wchar_t>(0xFFFD);
        report("invalid_truncated_4byte", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 3. Overlong 2-byte encoding of '/': 0xC0 cannot start a sequence, 0xAF is a
    //    lone continuation byte -> two U+FFFD.
    {
        const std::string utf8 = "\xC0\xAF";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide.size() == 2 &&
                        wide[0] == static_cast<wchar_t>(0xFFFD) &&
                        wide[1] == static_cast<wchar_t>(0xFFFD);
        report("invalid_overlong_2byte", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 4. Overlong 3-byte encoding: the sequence has the right shape but decodes to
    //    U+0000. Under the maximal-subpart rule (W3C/WHATWG, and what Python, ICU,
    //    browsers and Go do) the lead byte alone is the maximal subpart, so the three
    //    bytes are three ill-formed subsequences -> three U+FFFD.
    {
        const std::string utf8 = "\xE0\x80\x80";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide == std::wstring(3, static_cast<wchar_t>(0xFFFD));
        report("invalid_overlong_3byte", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 5. An encoded surrogate (U+D800): same maximal-subpart rule -> three U+FFFD.
    {
        const std::string utf8 = "\xED\xA0\x80";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide == std::wstring(3, static_cast<wchar_t>(0xFFFD));
        report("invalid_encoded_surrogate", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 6. A code point beyond U+10FFFF (0xF4 0x90 ...): four ill-formed bytes -> four U+FFFD.
    {
        const std::string utf8 = "\xF4\x90\x80\x80";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide == std::wstring(4, static_cast<wchar_t>(0xFFFD));
        report("invalid_beyond_max", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 7. Invalid bytes between valid ones: the valid neighbours survive.
    {
        const std::string utf8 = "a\x80\xF0\x9F\x98" "b";
        const std::wstring wide = npp::unicode::utf8ToWide(utf8);
        const bool ok = wide.size() == 4 &&
                        wide[0] == static_cast<wchar_t>('a') &&
                        wide[1] == static_cast<wchar_t>(0xFFFD) &&
                        wide[2] == static_cast<wchar_t>(0xFFFD) &&
                        wide[3] == static_cast<wchar_t>('b');
        report("invalid_between_valid", ok,
               "utf8=[" + hexBytes(utf8) + "] wide=[" + hexWide(wide) + "]");
    }

    // 8. The strict variant rejects the same input.
    {
        std::wstring out = L"untouched";
        const bool rejected = !npp::unicode::tryUtf8ToWide("\x80", 1, out) && out == L"untouched";
        const bool accepted = npp::unicode::tryUtf8ToWide("ok", 2, out) && out == L"ok";
        report("invalid_strict_variant", rejected && accepted,
               "invalid_rejected=" + std::string(rejected ? "yes" : "no") +
                   " valid_accepted=" + std::string(accepted ? "yes" : "no"));
    }
}

void testEmbeddedNul()
{
    // 5 bytes with two embedded NUL bytes: the conversion must be by length,
    // not by strlen (strlen of this buffer is 1).
    const std::string buffer("A\0B\0C", 5);
    const std::wstring wide = npp::unicode::utf8ToWide(buffer);
    const std::string back = npp::unicode::wideToUtf8(wide);

    const bool ok = wide.size() == 5 &&
                    wide[0] == static_cast<wchar_t>('A') &&
                    wide[1] == static_cast<wchar_t>(0) &&
                    wide[2] == static_cast<wchar_t>('B') &&
                    wide[3] == static_cast<wchar_t>(0) &&
                    wide[4] == static_cast<wchar_t>('C') &&
                    back.size() == 5 && back[1] == '\0' && back[3] == '\0';
    report("embedded_nul_by_length", ok,
           "strlen=" + std::to_string(std::strlen(buffer.c_str())) +
               " bytes=" + std::to_string(buffer.size()) +
               " wide_units=" + std::to_string(wide.size()) +
               " wide=[" + hexWide(wide) + "] back=[" + hexBytes(back) + "]");
}

void testWideUtf8WideStability()
{
    const std::string mixed = std::string("ASCII ") + "\xC3\xB1" + " " + "\xE2\x82\xAC" +
                              " " + "\xF0\x9F\x98\x80" + " tail";
    const std::wstring once = npp::unicode::utf8ToWide(mixed);
    const std::string utf8 = npp::unicode::wideToUtf8(once);
    const std::wstring twice = npp::unicode::utf8ToWide(utf8);

    const bool ok = once == twice && utf8 == mixed;
    report("wide_utf8_wide_stable", ok,
           "units=" + std::to_string(once.size()) +
               " bytes=" + std::to_string(utf8.size()) +
               " equal=" + std::string(once == twice ? "yes" : "no") +
               " bytes_equal=" + std::string(utf8 == mixed ? "yes" : "no"));
}

void testLongString()
{
    // 100 000 code points: 25 000 repetitions of "a" + U+00F1 + U+20AC + U+1F600.
    const std::string pattern = std::string("a") + "\xC3\xB1" + "\xE2\x82\xAC" + "\xF0\x9F\x98\x80";
    {
        std::string big;
        big.reserve(pattern.size() * 25000);
        for (int i = 0; i < 25000; ++i)
            big += pattern;
        report("long_string_setup", big.size() == pattern.size() * 25000,
               "bytes=" + std::to_string(big.size()) + " code_points=100000");
        const std::wstring wide = npp::unicode::utf8ToWide(big);
        const std::string back = npp::unicode::wideToUtf8(wide);

        // On UTF-32 one code point is one unit; on UTF-16 the 25 000 astral
        // characters take two units each.
        const std::size_t expectedUnits =
            npp::unicode::wideIsUtf32 ? 100000u : 125000u;
        const bool ok = wide.size() == expectedUnits &&
                        back.size() == big.size() &&
                        back == big &&
                        wide[0] == static_cast<wchar_t>('a') &&
                        wide[99999] == static_cast<wchar_t>(0x1F600);
        report("long_string_round_trip", ok,
               "code_points=100000 expected_units=" + std::to_string(expectedUnits) +
                   " units=" + std::to_string(wide.size()) +
                   " bytes_back=" + std::to_string(back.size()) +
                   " equal=" + std::string(back == big ? "yes" : "no"));
    }
}

void testInvalidWide()
{
    if constexpr (npp::unicode::wideIsUtf32)
    {
        // A value beyond U+10FFFF and an encoded surrogate: one U+FFFD each.
        const std::wstring input = std::wstring(1, static_cast<wchar_t>(0x110000)) +
                                   std::wstring(1, static_cast<wchar_t>(0xD800)) +
                                   std::wstring(1, static_cast<wchar_t>('x'));
        const std::string utf8 = npp::unicode::wideToUtf8(input);
        const bool ok = utf8 == "\xEF\xBF\xBD\xEF\xBF\xBDx";
        report("invalid_wide_to_utf8", ok,
               "input=[" + hexWide(input) + "] utf8=[" + hexBytes(utf8) + "]");
    }
    else
    {
        // An unpaired high surrogate and an unpaired low surrogate: one U+FFFD each.
        const std::wstring input = std::wstring(1, static_cast<wchar_t>(0xD83D)) +
                                   std::wstring(1, static_cast<wchar_t>(0xDE00)) +
                                   std::wstring(1, static_cast<wchar_t>('x'));
        const std::string utf8 = npp::unicode::wideToUtf8(input);
        const bool ok = utf8 == "\xEF\xBF\xBD\xEF\xBF\xBDx";
        report("invalid_wide_to_utf8", ok,
               "input=[" + hexWide(input) + "] utf8=[" + hexBytes(utf8) + "]");
    }
}

void testPartialConversion()
{
    // A character cut in half at the end of the buffer is not converted.
    {
        std::size_t notProcessed = 0;
        const std::wstring wide = npp::unicode::utf8ToWidePartial("abc\xF0\x9F\x98", 6, &notProcessed);
        const bool ok = wide == L"abc" && notProcessed == 3;
        report("partial_cut_character", ok,
               "wide=[" + hexWide(wide) + "] bytes_not_processed=" + std::to_string(notProcessed));
    }

    // A complete buffer leaves nothing unprocessed.
    {
        std::size_t notProcessed = 99;
        const std::wstring wide = npp::unicode::utf8ToWidePartial("abc", 3, &notProcessed);
        const bool ok = wide == L"abc" && notProcessed == 0;
        report("partial_complete_buffer", ok,
               "wide=[" + hexWide(wide) + "] bytes_not_processed=" + std::to_string(notProcessed));
    }
}

void testEmptyAndHelpers()
{
    // Empty input.
    const std::wstring emptyWide = npp::unicode::utf8ToWide("", 0);
    const std::string emptyUtf8 = npp::unicode::wideToUtf8(static_cast<const wchar_t*>(nullptr), 0);
    const bool ok = emptyWide.empty() && emptyUtf8.empty();
    report("empty_input", ok,
           "wide_units=" + std::to_string(emptyWide.size()) +
               " utf8_bytes=" + std::to_string(emptyUtf8.size()));

    // The C-string overloads stop at the first NUL.
    const std::wstring cWide = npp::unicode::utf8ToWideCString("abc");
    const std::string cUtf8 = npp::unicode::wideToUtf8CString(L"abc");
    const bool okC = cWide == L"abc" && cUtf8 == "abc";
    report("cstring_overloads", okC,
           "wide=[" + hexWide(cWide) + "] utf8=[" + hexBytes(cUtf8) + "]");

    // Helpers.
    const bool okHelpers = npp::unicode::utf8SequenceLength(0x41) == 1 &&
                           npp::unicode::utf8SequenceLength(0xC3) == 2 &&
                           npp::unicode::utf8SequenceLength(0xE2) == 3 &&
                           npp::unicode::utf8SequenceLength(0xF0) == 4 &&
                           npp::unicode::utf8SequenceLength(0x80) == 0 &&
                           npp::unicode::utf8SequenceLength(0xC0) == 0 &&
                           npp::unicode::utf8SequenceLength(0xF5) == 0 &&
                           npp::unicode::utf8EncodedLength(0x41) == 1 &&
                           npp::unicode::utf8EncodedLength(0x00F1) == 2 &&
                           npp::unicode::utf8EncodedLength(0x20AC) == 3 &&
                           npp::unicode::utf8EncodedLength(0x1F600) == 4 &&
                           npp::unicode::utf8EncodedLength(0xD800) == 0 &&
                           npp::unicode::utf8EncodedLength(0x110000) == 0;
    report("helper_lengths", okHelpers,
           "seq_len(41,C3,E2,F0,80,C0,F5)=" +
               std::to_string(npp::unicode::utf8SequenceLength(0x41)) + "," +
               std::to_string(npp::unicode::utf8SequenceLength(0xC3)) + "," +
               std::to_string(npp::unicode::utf8SequenceLength(0xE2)) + "," +
               std::to_string(npp::unicode::utf8SequenceLength(0xF0)) + "," +
               std::to_string(npp::unicode::utf8SequenceLength(0x80)) + "," +
               std::to_string(npp::unicode::utf8SequenceLength(0xC0)) + "," +
               std::to_string(npp::unicode::utf8SequenceLength(0xF5)));

    // Validity check.
    const bool okValid = npp::unicode::isValidUtf8("a\xC3\xB1\xE2\x82\xAC\xF0\x9F\x98\x80", 10) &&
                         !npp::unicode::isValidUtf8("\x80", 1) &&
                         !npp::unicode::isValidUtf8("\xC0\xAF", 2) &&
                         !npp::unicode::isValidUtf8("\xE0\x80\x80", 3);
    report("is_valid_utf8", okValid, "valid=1 lone_continuation=0 overlong2=0 overlong3=0");
}

void testOffsetMapping()
{
    // "a" + U+00F1 (2 bytes) + U+20AC (3 bytes) + U+1F600 (4 bytes)
    const std::string utf8 = std::string("a") + "\xC3\xB1" + "\xE2\x82\xAC" + "\xF0\x9F\x98\x80";

    // Byte offset -> wide code unit offset.
    const std::size_t byteOffsets[5] = { 0, 1, 3, 6, 10 };
    const std::size_t expectedWide[5] = { 0, 1, 2, 3, 4 };
    bool ok = true;
    std::string observed;
    for (int i = 0; i < 5; ++i)
    {
        const std::size_t got = npp::unicode::utf8OffsetToWideOffset(utf8.data(), utf8.size(), byteOffsets[i]);
        observed += std::to_string(byteOffsets[i]) + "->" + std::to_string(got) + " ";
        if (got != expectedWide[i])
            ok = false;
    }
    report("utf8_offset_to_wide_offset", ok, observed);

    // Wide code unit offset -> byte offset.
    const std::wstring wide = npp::unicode::utf8ToWide(utf8);
    const std::size_t unitOffsets[5] = { 0, 1, 2, 3, 4 };
    const std::size_t expectedBytes[5] = { 0, 1, 3, 6, 10 };
    ok = true;
    observed.clear();
    for (int i = 0; i < 5; ++i)
    {
        const std::size_t got = npp::unicode::wideOffsetToUtf8Offset(wide.data(), wide.size(), unitOffsets[i]);
        observed += std::to_string(unitOffsets[i]) + "->" + std::to_string(got) + " ";
        if (got != expectedBytes[i])
            ok = false;
    }
    report("wide_offset_to_utf8_offset", ok, observed);

    // An offset that points into the middle of a multi-byte character: the cut
    // character counts as the U+FFFD it decodes to (one unit).
    {
        const std::size_t got = npp::unicode::utf8OffsetToWideOffset(utf8.data(), utf8.size(), 2);
        const bool okCut = got == 2;
        report("utf8_offset_inside_char", okCut,
               "byte_offset=2 -> wide_offset=" + std::to_string(got) + " (expected 2)");
    }
}

}  // namespace

int main()
{
    std::printf("npp::unicode test suite (sizeof(wchar_t)=%u, wide=%s)\n",
                static_cast<unsigned>(sizeof(wchar_t)),
                npp::unicode::wideIsUtf32 ? "UTF-32" : "UTF-16");

    testAsciiRoundTrip();
    testBmpRoundTrip();
    testAstralPlane();
    testInvalidUtf8();
    testEmbeddedNul();
    testWideUtf8WideStability();
    testLongString();
    testInvalidWide();
    testPartialConversion();
    testOffsetMapping();
    testEmptyAndHelpers();

    std::printf("%d case(s), %d failure(s)\n", g_caseCount, g_failureCount);
    return g_failureCount == 0 ? 0 : 1;
}
