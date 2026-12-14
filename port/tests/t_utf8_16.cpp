// t_utf8_16.cpp - standalone harness for the byte-level UTF-16 <-> UTF-8 file
// converter PowerEditor/src/Utf8_16.{h,cpp}, adopted into the Linux port in
// phase P1 (port/PORT-PLAN.md §4).
//
// This is the REAL module, not a shape copy: the test links
// PowerEditor/src/Utf8_16.cpp directly. That translation unit compiles on its
// own since the P1 seam adoption (on Linux it includes no Parameters.h, no
// FileInterface.h and no <windows.h>), so every case below exercises the
// production code paths, including the portable branches added for the port:
//
//   * every BOM detection of determineEncoding() and
//     determineEncodingFromBOM();
//   * UTF-16 LE and BE with and without BOM, byte-exactly, in both
//     directions (Utf8_Iter and Utf16_Iter are the production classes);
//   * surrogate pairs (astral planes) in both directions, including the
//     byte-swapped BE form (the Linux replacement of _byteswap_ushort);
//   * the Linux replacement of IsTextUnicode(IS_TEXT_UNICODE_STATISTICS) --
//     the documented conservative heuristic in Utf8_16.cpp -- including its
//     documented deviation for BOM-less UTF-16LE with non-BMP-range text;
//   * truncated input in both directions (no crash, deterministic output);
//   * the documented Linux behaviour of Utf8_16_Write::openFile() (stub:
//     reports ERROR_FILE_NOT_FOUND, never pretends to have opened a file);
//   * sequential use of two readers, which guards the static first-chunk
//     nSkip logic inside Utf8_16_Read::convert().
//
// Exit code 0 = every case passed, 1 = at least one case failed.

#include "Utf8_16.h"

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
        std::printf("PASS  %-36s %s\n", name, observed.c_str());
    else
    {
        ++g_failureCount;
        std::printf("FAIL  %-36s %s\n", name, observed.c_str());
    }
}

std::string hex(const unsigned char* p, size_t n)
{
    static const char* digits = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < n; ++i)
    {
        if (i)
            s += ' ';
        s += digits[p[i] >> 4];
        s += digits[p[i] & 0xF];
    }
    return s;
}

std::string hex(const std::string& b) { return hex(reinterpret_cast<const unsigned char*>(b.data()), b.size()); }

bool bytesEqual(const std::string& a, const unsigned char* b, size_t n)
{
    return a.size() == n && (n == 0 || std::memcmp(a.data(), b, n) == 0);
}

std::string raw(const unsigned char* p, size_t n) { return std::string(reinterpret_cast<const char*>(p), n); }

struct ReadResult
{
    UniMode mode = uni8Bit;
    std::string out;
};

// Runs the real Utf8_16_Read::convert() on a private copy of the buffer (the
// converter may point its result into the input buffer for pass-through
// encodings) and copies the produced bytes out before the reader dies.
ReadResult readBytes(const unsigned char* p, size_t n)
{
    std::string buf(raw(p, n));
    Utf8_16_Read reader;
    size_t produced = reader.convert(&buf[0], buf.size());
    ReadResult r;
    r.mode = reader.getEncoding();
    r.out.assign(reader.getNewBuf(), produced);
    return r;
}

std::string writeBytes(const std::string& utf8, UniMode mode)
{
    Utf8_16_Write writer;
    writer.setEncoding(mode);
    size_t n = writer.convert(const_cast<char*>(utf8.data()), utf8.size());
    return std::string(writer.getNewBuf(), n);
}

} // namespace

int main()
{
    // ------------------------------------------------------------------
    // BOM table of the class, byte-exact.
    // ------------------------------------------------------------------
    {
        const unsigned char utf8Bom[] = {0xEF, 0xBB, 0xBF};
        const unsigned char beBom[]   = {0xFE, 0xFF, 0x00};
        const unsigned char leBom[]   = {0xFF, 0xFE, 0x00};
        const bool ok = std::memcmp(Utf8_16::k_Boms[uniUTF8], utf8Bom, 3) == 0
                     && std::memcmp(Utf8_16::k_Boms[uni16BE], beBom, 3) == 0
                     && std::memcmp(Utf8_16::k_Boms[uni16LE], leBom, 3) == 0;
        report("bom_table", ok, "k_Boms rows match the upstream constants");
    }

    // ------------------------------------------------------------------
    // determineEncodingFromBOM(): every BOM, truncated BOMs, no BOM.
    // ------------------------------------------------------------------
    {
        const unsigned char le[]        = {0xFF, 0xFE, 0x41, 0x00};
        const unsigned char be[]        = {0xFE, 0xFF, 0x00, 0x41};
        const unsigned char u8[]        = {0xEF, 0xBB, 0xBF, 'h'};
        const unsigned char none[]      = {'h', 'i'};
        const unsigned char u8Trunc[]   = {0xEF, 0xBB};
        const unsigned char leTrunc[]   = {0xFF};
        const bool ok = Utf8_16_Read::determineEncodingFromBOM(le, sizeof(le)) == uni16LE
                     && Utf8_16_Read::determineEncodingFromBOM(be, sizeof(be)) == uni16BE
                     && Utf8_16_Read::determineEncodingFromBOM(u8, sizeof(u8)) == uniUTF8
                     && Utf8_16_Read::determineEncodingFromBOM(none, sizeof(none)) == uni8Bit
                     && Utf8_16_Read::determineEncodingFromBOM(u8Trunc, sizeof(u8Trunc)) == uni8Bit
                     && Utf8_16_Read::determineEncodingFromBOM(leTrunc, sizeof(leTrunc)) == uni8Bit;
        report("detect_boms", ok, "LE/BE/UTF-8 BOMs detected, truncated ones rejected");
    }

    // ------------------------------------------------------------------
    // Read direction: UTF-8 with and without BOM, ASCII 7-bit.
    // ------------------------------------------------------------------
    {
        const unsigned char in[] = {0xEF, 0xBB, 0xBF, 'h', 'i'};
        const ReadResult r = readBytes(in, sizeof(in));
        const bool ok = r.mode == uniUTF8 && bytesEqual(r.out, reinterpret_cast<const unsigned char*>("hi"), 2);
        report("utf8_bom_read", ok, "uniUTF8, BOM skipped, out=" + hex(r.out));
    }
    {
        // 2-byte and 3-byte sequences without a BOM pass through unchanged.
        const std::string in = std::string("h") + "\xC3\xA9" + "\xE2\x82\xAC";
        const ReadResult r = readBytes(reinterpret_cast<const unsigned char*>(in.data()), in.size());
        const bool ok = r.mode == uniUTF8_NoBOM && r.out == in;
        report("utf8_nobom_passthrough", ok, "uniUTF8_NoBOM, byte-identical");
    }
    {
        const unsigned char in[] = {'h', 'e', 'l', 'l', 'o'};
        const ReadResult r = readBytes(in, sizeof(in));
        const bool ok = r.mode == uni7Bit && r.out == "hello";
        report("ascii7_read", ok, "uni7Bit passthrough");
    }

    // ------------------------------------------------------------------
    // Write direction: byte-exact UTF-16LE/BE code units.
    // ------------------------------------------------------------------
    {
        const std::string out = writeBytes("hi", uni16LE_NoBOM);
        const unsigned char expected[] = {0x68, 0x00, 0x69, 0x00};
        report("utf16le_exact_bytes", bytesEqual(out, expected, sizeof(expected)), "out=" + hex(out));
    }
    {
        const std::string out = writeBytes("hi", uni16BE_NoBOM);
        const unsigned char expected[] = {0x00, 0x68, 0x00, 0x69};
        report("utf16be_exact_bytes", bytesEqual(out, expected, sizeof(expected)), "out=" + hex(out));
    }
    {
        const std::string out = writeBytes("hi", uniUTF8);
        const unsigned char expected[] = {0xEF, 0xBB, 0xBF, 'h', 'i'};
        report("utf8_write_bom", bytesEqual(out, expected, sizeof(expected)), "out=" + hex(out));
    }

    // ------------------------------------------------------------------
    // Round trips through the real writer and reader, with BOM.
    // ------------------------------------------------------------------
    {
        const std::string text = std::string("hello ") + "\xC3\xB1" + " " + "\xE2\x82\xAC" + " " + "\xF0\x9F\x98\x80";
        const std::string encoded = writeBytes(text, uni16LE);
        const bool hasBom = encoded.size() >= 2 && encoded[0] == '\xFF' && encoded[1] == '\xFE';
        const ReadResult r = readBytes(reinterpret_cast<const unsigned char*>(encoded.data()), encoded.size());
        const bool ok = hasBom && r.mode == uni16LE && r.out == text;
        report("utf16le_bom_round_trip", ok, "LE+BOM, mixed BMP + astral text");
    }
    {
        const std::string text = std::string("hello ") + "\xC3\xB1" + " " + "\xE2\x82\xAC" + " " + "\xF0\x9F\x98\x80";
        const std::string encoded = writeBytes(text, uni16BE);
        const bool hasBom = encoded.size() >= 2 && encoded[0] == '\xFE' && encoded[1] == '\xFF';
        const ReadResult r = readBytes(reinterpret_cast<const unsigned char*>(encoded.data()), encoded.size());
        const bool ok = hasBom && r.mode == uni16BE && r.out == text;
        report("utf16be_bom_round_trip", ok, "BE+BOM (exercises the byte swap), same text");
    }

    // ------------------------------------------------------------------
    // BOM-less UTF-16LE: what the port's statistics heuristic detects and
    // what it deliberately does not.
    // ------------------------------------------------------------------
    {
        const unsigned char in[] = {0x68, 0x00, 0x69, 0x00};
        const ReadResult r = readBytes(in, sizeof(in));
        const bool ok = r.mode == uni16LE_NoBOM && r.out == "hi";
        report("utf16le_nobom_ascii_detected", ok, "pure-ASCII UTF-16LE without BOM -> uni16LE_NoBOM");
    }
    {
        // U+00E9 (é) sits in the low half of a code unit, so the high byte
        // stays NUL: still detected.
        const unsigned char in[] = {0x68, 0x00, 0xE9, 0x00};
        const ReadResult r = readBytes(in, sizeof(in));
        const unsigned char expected[] = {'h', 0xC3, 0xA9};
        const bool ok = r.mode == uni16LE_NoBOM && bytesEqual(r.out, expected, sizeof(expected));
        report("utf16le_nobom_latin1_detected", ok, "high byte still NUL -> detected, out=" + hex(r.out));
    }
    {
        // U+20AC (€) has a non-NUL high byte: the documented deviation. The
        // Windows IsTextUnicode call may or may not accept such a buffer
        // (its thresholds are undocumented); the port falls through to the
        // UTF-8/ANSI scan, and the NUL byte makes that answer uni8Bit.
        const unsigned char in[] = {0x68, 0x00, 0xAC, 0x20};
        const ReadResult r = readBytes(in, sizeof(in));
        const bool ok = r.mode == uni8Bit && r.out == raw(in, sizeof(in));
        report("utf16le_nobom_nonlatin1_not_detected", ok,
               "documented deviation: falls to uni8Bit passthrough");
    }

    // ------------------------------------------------------------------
    // Surrogate pairs, byte-exact, both directions and both endians.
    // ------------------------------------------------------------------
    {
        const std::string out = writeBytes("\xF0\x9F\x98\x80", uni16LE_NoBOM);
        const unsigned char expected[] = {0x3D, 0xD8, 0x00, 0xDE};
        report("surrogate_write_le", bytesEqual(out, expected, sizeof(expected)), "U+1F600 -> D83D DE00 LE");
    }
    {
        const std::string out = writeBytes("\xF0\x9F\x98\x80", uni16BE_NoBOM);
        const unsigned char expected[] = {0xD8, 0x3D, 0xDE, 0x00};
        report("surrogate_write_be", bytesEqual(out, expected, sizeof(expected)), "U+1F600 -> D83D DE00 BE");
    }
    {
        const unsigned char in[] = {0xFF, 0xFE, 0x3D, 0xD8, 0x00, 0xDE};
        const ReadResult r = readBytes(in, sizeof(in));
        const unsigned char expected[] = {0xF0, 0x9F, 0x98, 0x80};
        const bool ok = r.mode == uni16LE && bytesEqual(r.out, expected, sizeof(expected));
        report("surrogate_read_le", ok, "LE surrogate pair -> 4-byte UTF-8");
    }
    {
        const unsigned char in[] = {0xFE, 0xFF, 0xD8, 0x3D, 0xDE, 0x00};
        const ReadResult r = readBytes(in, sizeof(in));
        const unsigned char expected[] = {0xF0, 0x9F, 0x98, 0x80};
        const bool ok = r.mode == uni16BE && bytesEqual(r.out, expected, sizeof(expected));
        report("surrogate_read_be", ok, "BE surrogate pair -> 4-byte UTF-8");
    }

    // ------------------------------------------------------------------
    // Truncated input: no crash, deterministic output.
    // ------------------------------------------------------------------
    {
        // UTF-8 sequence cut in the middle: the writer drops the partial
        // lead sequence (same code path as on Windows).
        const std::string out = writeBytes("\xE2\x82", uni16LE_NoBOM);
        report("truncated_utf8_write", out.empty(), "partial lead sequence dropped, out empty");
    }
    {
        // Odd-length UTF-16LE: cannot even form a code unit, so the buffer
        // falls to the UTF-8/ANSI scan and passes through unchanged.
        const unsigned char in[] = {0x68, 0x00, 0x69};
        const ReadResult r = readBytes(in, sizeof(in));
        const bool ok = r.mode == uni8Bit && r.out == raw(in, sizeof(in));
        report("truncated_utf16_read", ok, "odd-length buffer -> uni8Bit passthrough");
    }
    {
        // High surrogate followed by a single orphan byte: the pair is
        // dropped (same as on Windows), the preceding 'a' survives, and the
        // reader never touches memory past the buffer (checked by the
        // sanitizer build of this test).
        const unsigned char in[] = {0xFF, 0xFE, 0x61, 0x00, 0x3D, 0xD8, 0x00};
        const ReadResult r = readBytes(in, sizeof(in));
        const bool ok = r.mode == uni16LE && r.out == "a";
        report("truncated_surrogate_read", ok, "truncated pair dropped, 'a' survives");
    }

    // ------------------------------------------------------------------
    // The documented Linux behaviour of Utf8_16_Write::openFile(): the
    // Win32 file backend (FileInterface.cpp) is not portable yet, so the
    // port reports ERROR_FILE_NOT_FOUND instead of pretending to have
    // opened a file.
    // ------------------------------------------------------------------
    {
        Utf8_16_Write writer;
        writer.setEncoding(uni16LE);
        const bool opened = writer.openFile(L"t_utf8_16_should_never_exist.txt");
        const DWORD err = writer.getLastFileErrorState();
        const bool wrote = writer.writeFile("hi", 2);
        const bool ok = !opened && err == ERROR_FILE_NOT_FOUND && !wrote;
        report("openfile_stub_reports_error", ok,
               "openFile=false, error=ERROR_FILE_NOT_FOUND, writeFile=false");
    }

    // ------------------------------------------------------------------
    // Two readers used sequentially: guards the static first-chunk nSkip
    // logic inside Utf8_16_Read::convert().
    // ------------------------------------------------------------------
    {
        const unsigned char leWithBom[] = {0xFF, 0xFE, 0x68, 0x00, 0x69, 0x00};
        const unsigned char u8WithBom[] = {0xEF, 0xBB, 0xBF, 'h', 'i'};
        const ReadResult first = readBytes(leWithBom, sizeof(leWithBom));
        const ReadResult second = readBytes(u8WithBom, sizeof(u8WithBom));
        const bool ok = first.mode == uni16LE && first.out == "hi"
                     && second.mode == uniUTF8 && second.out == "hi";
        report("two_readers_sequential", ok, "shared static nSkip stays correct");
    }

    std::printf("\n%d cases, %d failures\n", g_caseCount, g_failureCount);
    return g_failureCount == 0 ? 0 : 1;
}
