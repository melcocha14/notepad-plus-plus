# Unit tests — portable UTF-8 ↔ wide converter

Tests for `PowerEditor/src/platform/npp_unicode.{h,cpp}`, the first component of the
Linux platform seam (`port/PORT-PLAN.md`, phase P1, decision D6: `wchar_t` is kept
and treated as UTF-32 on Linux).

The converter itself is **not** wired into Notepad++ yet: the rewire of
`PowerEditor/src/MISC/Common/Common.cpp` is the next unit, because it cannot be
compile-verified until the `platform/` build seam exists. These tests therefore
exercise the module standalone.

## Layout

| File | Purpose |
| --- | --- |
| `t_unicode.cpp` | the test binary: 26 cases, PASS/FAIL per case, exit code 1 on any failure |
| `t_compat_seam.sh` | the test script for the Win32 compatibility seam: 7 cases, PASS/FAIL per case, exit code 1 on any failure |
| `Makefile` | builds `t_unicode` (normal and sanitizer flavours) |
| `compile_flags.txt` | include path for clangd/LSP |
| `.gitignore` | keeps the build artefacts out of the repository |

## The Win32 compatibility seam — `t_compat_seam.sh`

```sh
bash port/tests/t_compat_seam.sh
```

The seam (`PowerEditor/src/platform/npp_compat.h`) replaces `<windows.h>` on Linux and
turns every Win32 call into a compile error whose message starts with the fixed
prefix `npp-port:`. The script proves that property:

| Case | What it proves |
| --- | --- |
| `case 1` | a translation unit that calls `CreateWindowExW` **fails** to compile and the output contains `npp-port: CreateWindowExW` |
| `case 1b` | the ANSI spelling `CreateWindowEx` fails too — the seam covers the API, not one spelling of it |
| `case 1c` | an undeclared `WM_*` constant is reported as an undeclared identifier (the seam deliberately does not define the constants) |
| `case 2` | a translation unit that includes the seam and uses only portable code compiles with exit code 0 |
| `case 3` | `#include <windows.h>` with the shim directory on the include path resolves to the seam (`HWND` is usable) |
| `case 3b` | without the shim on the include path, `<windows.h>` does **not** resolve — so the shim is what makes it work |
| `case 4` | the seam is safe to include twice |

The scratch files live in a fresh temporary directory outside the repository and are
removed when the script ends.

## Build and run

```sh
cd port/tests
make            # builds ./t_unicode
make test       # builds and runs it
make sanitize   # builds and runs it under ASan + UBSan
```

The compiler flags are `-std=c++17 -O2 -Wall -Wextra -Werror`
(`CXXFLAGS ?=` in the `Makefile`, so they can be overridden from the environment).
The module compiles with **0 diagnostics** under `-Wall -Wextra -Werror`.

### Exact commands and exit codes

| Command | Exit code | Meaning |
| --- | --- | --- |
| `make` | `0` | `t_unicode` was built |
| `./t_unicode` | `0` | every case passed |
| `./t_unicode` | `1` | at least one case failed (the failing case prints `FAIL`) |
| `make sanitize` | `0` | every case passed and no ASan/UBSan report was emitted |

## What each case proves

| Case | What it proves |
| --- | --- |
| `ascii_round_trip` | plain ASCII survives UTF-8 → wide → UTF-8 unchanged, and the length is preserved |
| `bmp_round_trip` | the BMP round-trips, including the 2-byte sequence of U+00F1 (`C3 B1`) and the 3-byte sequence of U+20AC (`E2 82 AC`); the decoded code points are checked individually |
| `astral_round_trip` | U+1F600 (4-byte UTF-8, `F0 9F 98 80`) round-trips byte-exactly |
| `astral_not_split` | on Linux (`sizeof(wchar_t) == 4`) the astral character is **one** UTF-32 unit `0x1F600`, *not* a surrogate pair; on Windows the same input is the surrogate pair `D83D DE00` |
| `invalid_lone_continuation` | a lone continuation byte (`80`) yields exactly one U+FFFD and does not crash |
| `invalid_truncated_4byte` | a truncated 4-byte sequence (`F0 9F 98`) yields exactly one U+FFFD |
| `invalid_overlong_2byte` | the overlong 2-byte encoding of `/` (`C0 AF`) yields two U+FFFD (`C0` cannot start a sequence, `AF` is a lone continuation byte) |
| `invalid_overlong_3byte` | the overlong 3-byte encoding (`E0 80 80`) yields three U+FFFD: the lead byte alone is the maximal subpart and each continuation byte is ill-formed on its own |
| `invalid_encoded_surrogate` | the encoded surrogate `ED A0 80` (U+D800) yields three U+FFFD, same rule |
| `invalid_beyond_max` | `F4 90 80 80` (beyond U+10FFFF) yields four U+FFFD, same rule |
| `invalid_between_valid` | invalid bytes between valid ones do not destroy the valid neighbours (`a` + 2×U+FFFD + `b`) |
| `invalid_strict_variant` | `tryUtf8ToWide()` rejects ill-formed input and leaves the output untouched, and accepts well-formed input |
| `embedded_nul_by_length` | a 5-byte buffer with two embedded NUL bytes converts **by length, not by `strlen`** (`strlen` is 1, the result is 5 units / 5 bytes, NULs preserved) |
| `wide_utf8_wide_stable` | wide → UTF-8 → wide is stable for a mixed string (ASCII + U+00F1 + U+20AC + U+1F600) |
| `long_string_setup` / `long_string_round_trip` | 100 000 code points (250 000 bytes) convert without an off-by-one in the buffer sizing: 100 000 wide units on Linux (125 000 on Windows, because the astral characters take two UTF-16 units) and the bytes come back identical |
| `invalid_wide_to_utf8` | an unpaired surrogate (UTF-16) / a value above U+10FFFF and an encoded surrogate (UTF-32) each become one U+FFFD |
| `partial_cut_character` | `utf8ToWidePartial()` leaves a character that was cut in half at the end of the buffer unconverted and reports the byte count (3) |
| `partial_complete_buffer` | a complete buffer leaves nothing unprocessed |
| `utf8_offset_to_wide_offset` | the byte-offset → wide-offset mapping the `char2wchar(..., mstart, mend, ...)` overload needs (`0→0, 1→1, 3→2, 6→3, 10→4`) |
| `wide_offset_to_utf8_offset` | the wide-offset → byte-offset mapping the `wchar2char(..., mstart, mend, ...)` overload needs (`0→0, 1→1, 2→3, 3→6, 4→10`) |
| `utf8_offset_inside_char` | an offset pointing into the middle of a multi-byte character counts the cut character as the U+FFFD it decodes to |
| `empty_input` | empty input yields empty output on both directions |
| `cstring_overloads` | the `…CString` overloads stop at the first NUL |
| `helper_lengths` | `utf8SequenceLength()` and `utf8EncodedLength()` agree with the RFC 3629 table |
| `is_valid_utf8` | `isValidUtf8()` accepts well-formed input and rejects the ill-formed cases above |

## The replacement policy (what the converter promises)

Ill-formed UTF-8 is never an error and never reads out of bounds. It is replaced by
**one U+FFFD per ill-formed subsequence**, following the maximal-subpart practice of
W3C/WHATWG — the same counts Python, ICU, browsers and Go report:

* a byte that cannot start a well-formed sequence (`80`–`C1`, `F5`–`FF`) is one
  subsequence on its own;
* a lead byte (`C2`–`F4`) whose continuation bytes are missing, because the buffer ends
  or a non-continuation byte follows, is one subsequence together with the continuation
  bytes actually present;
* a lead byte whose complete sequence turns out to be overlong, an encoded surrogate or
  outside `U+0000`–`U+10FFFF` is **one subsequence by itself**, and each continuation
  byte after it is one on its own too. Hence `E0 80 80` → three U+FFFD and
  `F4 90 80 80` → four. Consuming the whole sequence, as an earlier revision of this
  module did, reported 1 and diverged from every conforming decoder.

The wide → UTF-8 direction uses the same rule: an unpaired surrogate (UTF-16) or a
value above U+10FFFF (UTF-32) becomes one U+FFFD.

`tryUtf8ToWide()` is the strict variant (reports ill-formed input instead of
replacing it) and `utf8ToWidePartial()` is the variant that leaves a character cut
in half at the end of the buffer unconverted — the behaviour
`WcharMbcsConvertor::char2wchar()` needs for the file loader.

## Length semantics

Every entry point takes an explicit length, and lengths are always **code units of
the source**, never characters:

* `utf8ToWide(p, n)` converts exactly `n` **bytes**;
* `wideToUtf8(p, n)` converts exactly `n` **wide code units** (one astral character
  is two units on Windows, one on Linux);
* embedded NUL bytes and NUL code units are ordinary data and are preserved;
* nothing is NUL-terminated by contract — the `…CString` overloads are the ones
  that stop at the first NUL.

## The byte-level file converter — `t_utf8_16.cpp`

Appended for the P1 adoption of `PowerEditor/src/Utf8_16.{h,cpp}` (build rules at
the end of the `Makefile`; the original targets above are extended by extra
prerequisites, not rewritten).

```sh
cd port/tests
make t_utf8_16_run          # build and run the 22 cases
make sanitize               # also runs it under ASan + UBSan
```

This harness links the **real** `PowerEditor/src/Utf8_16.cpp`: since the P1 seam
adoption that translation unit compiles on Linux with no Windows header at all
(no `Parameters.h`, no `FileInterface.h`), so every case exercises the production
code, including the portable branches added for the port.

| Case | What it proves |
| --- | --- |
| `bom_table` | `k_Boms` rows match the upstream constants byte-exactly |
| `detect_boms` | `determineEncodingFromBOM()` detects LE/BE/UTF-8 BOMs and rejects truncated ones |
| `utf8_bom_read` / `utf8_nobom_passthrough` / `ascii7_read` | the read-side pass-through encodings keep their upstream meaning |
| `utf16le_exact_bytes` / `utf16be_exact_bytes` / `utf8_write_bom` | the writer produces byte-exact UTF-16 code units and the UTF-8 BOM |
| `utf16le_bom_round_trip` / `utf16be_bom_round_trip` | UTF-8 → UTF-16 (LE and BE, with BOM) → UTF-8 is byte-identical for mixed BMP + astral text; the BE path exercises the portable replacement of `_byteswap_ushort` |
| `utf16le_nobom_ascii_detected` / `utf16le_nobom_latin1_detected` | the Linux replacement of `IsTextUnicode(IS_TEXT_UNICODE_STATISTICS)` detects BOM-less UTF-16LE whose code units all have a NUL high byte |
| `utf16le_nobom_nonlatin1_not_detected` | the documented deviation: code units with a non-NUL high byte (≥ U+0100, e.g. `€`) are **not** claimed; the buffer falls to the same UTF-8/ANSI scan Windows falls back to when `IsTextUnicode` returns FALSE |
| `surrogate_write_le` / `surrogate_write_be` / `surrogate_read_le` / `surrogate_read_be` | U+1F600 round-trips through the surrogate pair `D83D DE00`, byte-exactly, both endians, both directions |
| `truncated_utf8_write` / `truncated_utf16_read` / `truncated_surrogate_read` | truncated input is deterministic and touches no memory outside the buffers (the sanitizer build proves the "no outside memory" part) |
| `openfile_stub_reports_error` | `Utf8_16_Write::openFile()` on Linux is the documented stub: it reports `ERROR_FILE_NOT_FOUND` and never pretends to have opened a file |
| `two_readers_sequential` | two `Utf8_16_Read` instances in one process stay correct despite the shared static first-chunk `nSkip` in `convert()` |

The `utf16be`/surrogate cases pin the Linux replacement of `_byteswap_ushort` (a
plain 16-bit byte exchange with the identical value), and
`utf16le_nobom_nonlatin1_not_detected` pins the one deliberate behavioural
divergence of the port (see the comment on `nppLooksLikeUtf16leStatistics()` in
`Utf8_16.cpp`).
