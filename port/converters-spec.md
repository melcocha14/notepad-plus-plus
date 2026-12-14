# WcharMbcsConvertor recable — specification for the worker

Status: **spec ready, implementation not started.** The four methods below still call Win32
(`MultiByteToWideChar` / `WideCharToMultiByte`) in `PowerEditor/src/MISC/Common/Common.cpp`.
`string2wstring` and `wstring2string` are already recabled (commit `86c654829`); these four are the
delicate remainder, because their contract is not a plain round-trip.

Written from reading the current code, not from memory. Line numbers are from `Common.cpp` at
`86c654829` and will drift.

---

## The buffer the methods write into

`WcharMbcsConvertor::StringBuffer<T>` (`Common.h:95-127`):

- `sizeTo(n)` allocates `n + 1` elements (at least) and sets `_dataLen = n`. So **index `[n]` is a valid
  slot** and is zero-initialised on (re)allocation.
- `getSizeW()` / `getSizeA()` return `_dataLen`, i.e. whatever `sizeTo()` was last given — **including a
  trailing NUL if the writer chose to count it.**
- `empty()` sets `_dataLen = 0` and a NUL at `[0]` (or a static NUL if nothing was ever allocated).
- `operator T*()` yields the pointer.

Consequence: the NUL-placement difference between the `-1` and explicit-length branches is *observable*
through `getSizeW()`/`getSizeA()`, so it must be reproduced exactly, not normalised.

## Method 1 — `char2wchar(mbcs, codepage, int lenMbcs, int* pLenWc, int* pBytesNotProcessed)` (`:398`)

| Case | Windows behaviour to reproduce on Linux |
| --- | --- |
| null input | return `nullptr`, touch nothing |
| `lenMbcs == 0`, or `lenMbcs == -1 && mbcs[0] == 0` | `_wideCharStr.empty()`, return it |
| `lenMbcs == -1` | `*pLenWc` **includes** the terminator; `sizeTo(lenWc)`; NUL written at `[lenWc - 1]` |
| explicit length | `*pLenWc` **excludes** the terminator; `sizeTo(lenWc)`; NUL written at `[lenWc]` |
| explicit length, a character cut at the end | those bytes are **not** converted and are reported in `*pBytesNotProcessed` (never equal to `lenMbcs`, so callers always make progress) |
| explicit length, invalid bytes inside | Windows asks the system and may drop one trailing byte; on Linux the module replaces with U+FFFD. **Documented divergence** — do not pretend it is identical |

Linux implementation: `npp::unicode::utf8ToWideCString` for `-1`, `utf8ToWidePartial` for an explicit
length (it exists exactly for the `pBytesNotProcessed` contract), then `sizeTo` + the NUL placement above.

## Method 2 — `char2wchar(mbcs, codepage, intptr_t* mstart, intptr_t* mend, int mbcsLen)` (`:478`)

Converts the whole buffer, then **maps byte offsets to wide offsets** and may reset both to 0.

Traps, in order:
1. `mbcsLen == 0` (the default) means "use `-1`", i.e. NUL-terminated. `mbcsLen == -1` is passed through.
2. With `mbcsLen == -1` the returned `len` includes the terminator and the NUL goes to `[len - 1]`;
   otherwise `len` is the converted count and the NUL goes to `[len]`.
3. Mapping is guarded by `*mstart < mbcsLen2 && *mend <= mbcsLen2` — note **`<=`** here. `mbcsLen2` is
   `mbcsLen ? mbcsLen : strlen(...)`.
4. After mapping: `if (*mstart >= len || *mend > len) { *mstart = 0; *mend = 0; }` — that reset rule is part
   of the contract; callers use it to mean "no mapping".
5. Conversion failure (`len <= 0`) → `_wideCharStr.empty()` and both offsets 0.

Linux: `npp::unicode::utf8OffsetToWideOffset(mbcs, byteLength, offset)` is the mapping primitive, written
for exactly this.

## Method 3 — `wchar2char(wcs, codepage, int lenWc, int* pLenMbcs)` (`:525`)

Mirror of method 1. Same terminator rules on the byte side: `lenWc == -1` → `*pLenMbcs` includes the
terminator and NUL goes to `[lenMbcs - 1]`; explicit length → NUL at `[lenMbcs]`.
`lenWc` is a count of **wide code units**, which on Linux means code points (UTF-32), not UTF-16 units.

## Method 4 — `wchar2char(wcs, codepage, intptr_t* mstart, intptr_t* mend, int wcharLenIn, int* lenOut)` (`:556`)

Mirror of method 2, with one asymmetry that is easy to miss: the mapping guard here is
`*mstart < wcharLenIn2 && *mend < wcharLenIn2` — **`<` for both**, whereas method 2 uses `<=` for `mend`.
Reproduce the asymmetry; do not "fix" it in this unit.

## The codepage question

On Linux every `codepage` argument is treated as UTF-8 and `(void)codepage` is written, matching what
`string2wstring`/`wstring2string` already do (commit `86c654829`). A Windows-written legacy-codepage file
therefore decodes as UTF-8 and its invalid bytes become U+FFFD — visible, not silent garbage.
`encode()` (`Common.h:76`) composes methods 1 and 3 and needs no separate work; it inherits the decision.

## Test matrix the implementation must satisfy

Standalone harness, no application link needed (mirror `port/tests/t_unicode.cpp`'s style):

1. ASCII, BMP 3-byte (`ñ`), and astral 4-byte (U+1F600) through methods 1 and 3, round-tripping exactly.
2. **`-1` vs explicit length**: assert that `*pLenWc` differs by exactly one between them for the same text,
   and that `getSizeW()` reflects it. This is the trap most likely to be broken.
3. **`pBytesNotProcessed`**: a buffer ending in a half-character (e.g. `"ab\xF0\x9F\x98"`) reports 3
   unprocessed bytes and converts `"ab"`; a complete buffer reports 0.
4. **Offset mapping**: for a mixed UTF-8 string, byte offsets map to the expected wide offsets and back;
   `mend` at the exact end is accepted by method 2's `<=` and rejected by method 4's `<`.
5. **Reset rule**: offsets beyond the string produce `(0, 0)`.
6. Empty input and null input for all four.
7. Invalid UTF-8 inside the text: U+FFFD replacement, no crash, no out-of-bounds (run under ASan/UBSan).

## Erratum — where this spec was wrong

The implementation found four places where this document mis-described the code. The code wins; recorded here so
nobody "fixes" the implementation back toward the spec.

1. **"`mbcsLen == 0` means use `-1`" is unreachable.** Method 2 returns early for `mbcsLen == 0`
   (`if (mbcsLen == 0 || (mbcsLen == -1 && mbcs2Convert[0] == 0))`), so the `mbcsLen ? mbcsLen : -1` ternary
   only ever sees `-1` or a positive length.
2. **With `mbcsLen == -1` the offset mapping is skipped entirely.** `mbcsLen2 = mbcsLen ? mbcsLen : strlen(...)`
   evaluates to **-1**, so the `*mstart < mbcsLen2` guard can never pass. The `mstart`/`mend` overload is
   effectively a plain conversion when called with the default `-1`, and the offsets come back untouched.
   That is the existing behaviour and the port reproduces it.
3. **The reset rule does not fire for out-of-range offsets.** The guard rejects those first, leaving the
   offsets untouched. What actually triggers `(0, 0)` is a *mid-character* offset that maps to exactly `len`
   (the cut character counts as one U+FFFD).
4. **Method 1 needs a progress guard the spec omitted.** Windows never reports the whole buffer as
   unprocessed; a buffer made of a single incomplete character converts with one U+FFFD instead of setting
   `*pBytesNotProcessed == lenMbcs`. Reproduced, because callers advance by that value.

## What must NOT change

- The public signatures (261 call sites) and `Common.h`.
- The `_WIN32` bodies, character for character.
- `WcharMbcsConvertor`'s singleton and shared-buffer behaviour: the returned pointer is the internal buffer
  and is overwritten by the next call. Callers in `PowerEditor/src` rely on it being the same object.
