# Vendored-tree patches (intentional divergences)

Two patches, both required to build this port on Linux. **These are the only intentional divergences from
upstream in vendored code.** Every upstream sync must re-check exactly these two files and nothing else:
`scintilla/include/Sci_Position.h` and `lexilla/lexers/LexUser.cxx`.

Apply/verify with `git apply --check port/patches/000N-*.patch` against a pristine `master` checkout.

---

## 0001 — `scintilla/include/Sci_Position.h`

**Breaks:** the header uses `intptr_t` without including a header that declares it. GCC 14 rejects it:
`Sci_Position.h:21:9: error: 'intptr_t' does not name a type`. No other translation unit can be built until
this compiles, because every Scintilla interface header includes it.

**Fix:** one line, `#include <stdint.h>`, immediately after `<stddef.h>`. `<stdint.h>` rather than
`<cstdint>` because this header is documented as available to clients written in C. No `#ifdef`, nothing
else moved, valid for MSVC/VS2022 (which Notepad++ requires).

**Upstream target: Scintilla.** Upstream also relies on `intptr_t` in its position types without including
`<stdint.h>`; the missing include is theirs, not something Notepad++ introduced.

---

## 0002 — `lexilla/lexers/LexUser.cxx`

Two defects in the same file; the patch keeps them together because splitting one file's diff by hunk
would be cosmetic.

### (a) `<windows.h>` in a file that uses no Win32 API

The file included `<windows.h>` (line 24) while calling zero Win32 functions — no handles, no `TEXT()`, no
`CreateFile`. The only real MSVC dependency was `_itoa` (10 call sites). Once `<windows.h>` is gone, the
two `strlen` and two `strcmp` calls lose their transitive `<string.h>`, so `<cstdio>`, `<cstdlib>` and
`<cstring>` are included explicitly.

**Fix:** `_itoa` is replaced by a local `Itoa(int, char *, size_t)` helper that keeps `_itoa` under
`#ifdef _MSC_VER` — the Windows code path is literally unchanged — and uses `std::snprintf` elsewhere.
The buffer size is passed per call site because two sites write into the *middle* of a property-name
buffer (`"userDefine.nesting.00"`, one byte at offset 20, two bytes at offset 19), so a fixed-size
`snprintf` cannot serve both. Byte-identity of all ten generated property names was verified against a
reference `_itoa`.

### (b) self-recursive `IsADigit`

```cpp
static inline bool IsADigit(char ch)
{
    return IsASCII(ch) && IsADigit(ch);   // resolves to itself
}
```

`IsADigit(int)` lives in `namespace Lexilla` (`lexilla/lexlib/CharacterSet.h:102`) and `LexUser.cxx:39`
does `using namespace Lexilla;`. Because a `static` `IsADigit(char)` sits at the global scope of this
translation unit, unqualified lookup finds it there, and for a `char` argument the local overload is an
exact match that beats the `int` overload from the namespace. The inner call therefore recurses.

**Fix:** delete the local helper (4 lines). Unqualified `IsADigit(ch)` now resolves to
`Lexilla::IsADigit(int)`, which is what the expression always intended: ASCII check plus digit check.

**Honesty note — read this before calling it verified:** (b) is a defect by C++ lookup rules, but it was
**not reproduced at runtime**. Reaching it needs a fully configured UDL (number tokens and separators feed
`IsNumber`), and the spike's fixture does not get there. Two attempts with a minimal UDL configuration both
tokenised cleanly, and GCC's `-Winfinite-recursion` does not flag it because the recursion sits behind a
`&&` short-circuit. Removing a function whose only reachable effect is infinite recursion is safe, but the
change is *reasoned*, not *proven* by a failing-then-passing test. Do not describe it as reproduced.

**Why those attempts failed (native review, lineage `review-b7729f92616a8dee`):** the spike sent
`SCI_SETPROPERTY` *before* `SCI_SETILEXER`, and properties reach the lexer that is installed at the time, so
the UDL was never configured at all. The ordering is fixed and assertion 8c now proves a property reaches
the installed UDL lexer, which is the check that would have caught it. The recursion path itself is still
not covered (assertion 8d is labelled a smoke check): covering it needs a UDL with number tokens and
separators, which is real work in P4 where the UDL engine is ported. The review also flagged that the old
`style >= 0` condition was vacuous (`SCI_GETSTYLEAT` is non-negative for every normal result); that
assertion is gone.

**Upstream target: Notepad++, not Lexilla.** `lexilla/lexers/LexUser.cxx` does not exist in upstream
Lexilla 5.6.0 — no `LexUser.obj` in `lexilla.mak`, no `SCLEX_USER` in `SciLexer.h`. Notepad++ added the UDL
lexer into its vendored copy (the file's only commit here is `e93a5e7c3`, the 5.7.0/5.6.0 sync). A patch
for a file Lexilla never shipped cannot go to Lexilla.

---

## How these get offered upstream

Notepad++'s `AGENTS.md` says **"Do not modify `scintilla/` or `lexilla/`"** and **"Support Windows only"**,
and it rejects refactor-only or typo-only changes. So neither patch can be a pull request to Notepad++:

| Patch | Disposition |
| --- | --- |
| 0001 | Issue/PR to **Scintilla** upstream (their header, their missing include) |
| 0002 (a) | Portability report to **Notepad++** as an issue; the Windows path is untouched, so it is a legitimate cross-platform fix |
| 0002 (b) | **Issue** to **Notepad++** — it is a real defect in their own `LexUser.cxx`, and their rules make it a bug report rather than a PR |

The `linux` branch never merges into `master`; the fork is the product. Keeping this list at exactly two
files is what makes upstream syncs cheap — do not add a third divergence without deleting one.
