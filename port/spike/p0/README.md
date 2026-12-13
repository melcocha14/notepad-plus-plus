# P0 feasibility spike — native Linux port of Notepad++

Throwaway spike that answers one question:

> Do the **vendored** Scintilla 5.7.0 GTK backend and Lexilla 5.6.0 build and work on Linux,
> and can Notepad++'s own styling pipeline (`stylers.model.xml`) be applied to a Scintilla
> widget through Notepad++-style `SCI_*` message calls?

**Answer: yes.** Everything below was executed on this machine; the numbers are the observed
output, not expectations.

## Layout

| File | Purpose |
| --- | --- |
| `npp_styles.h` / `npp_styles.cpp` | Parses `PowerEditor/src/stylers.model.xml` (and `langs.model.xml`) with the vendored pugixml and applies it to a Scintilla widget |
| `main.cpp` | GtkApplication window with a Scintilla widget, runtime Lexilla lexer, `--self-test` |
| `sample.cpp` | C++ fixture (keywords, types, strings, numbers, comments) |
| `compat/windows.h` | Build shim for the vendored Lexilla (see *Build work-arounds*) |
| `Makefile` | Builds the vendored libraries (if absent) and the spike |

## Build and run

```sh
cd port/spike/p0
make            # builds scintilla/bin/libscintilla.so, lexilla/bin/liblexilla.so (if absent) and the spike
make self-test  # runs the 7 P0 assertions
make run        # opens sample.cpp in a GTK window
```

The vendored trees are never modified — only their (gitignored) build outputs are produced.

### Build work-arounds (no vendored file is touched)

1. `scintilla/include/Sci_Position.h:12-21` uses `intptr_t` but only includes `<stddef.h>`.
   That breaks `lexilla/src/Lexilla.cxx` (which includes `ILexer.h` first), so the Lexilla
   build gets `CXXFLAGS="-include cstdint"`.
2. `lexilla/lexers/LexUser.cxx:24` includes `<windows.h>` although the file uses **no** Win32
   API: it only needs `<string.h>` and MSVC's `_itoa()`. `compat/windows.h` (in this spike)
   is put on the include path of the Lexilla build only and provides exactly that.

   Without this shim `lexilla/src/Lexilla.cxx` fails to link, because it registers
   `lmUserDefine` (`lexilla/src/Lexilla.cxx:182,340`), i.e. the "user" lexer is *not*
   optional.

## `--self-test` output (exit code 0)

```
INFO  applied 2 keyword list(s) from .../PowerEditor/src/langs.model.xml
INFO  applied 5 global styles and 28 lexer styles from .../PowerEditor/src/stylers.model.xml
PASS  1 widget constructed, SCI_GETLENGTH equals the byte length of sample.cpp - SCI_GETLENGTH=1297, byte length of .../sample.cpp=1297
PASS  2 CreateLexer("cpp") non-null, SCI_GETLEXER == SCLEX_CPP - SCI_GETLEXER=3, SCLEX_CPP=3
PASS  3 lexing really ran, known keyword has the C++ instruction-word style - byte 1011 ("return"): SCI_GETSTYLEAT=5, expected SCE_C_WORD=5, style 0 = 0
PASS  4 styling really came from the XML - SCI_STYLEGETFORE(5)=16711680 (0x00FF0000), XML fgColor of WordsStyle "INSTRUCTION WORD"=16711680 (0x00FF0000)
PASS  5 margin + marker, SCI_MARKERGET has the bit set - SCI_MARKERADD(line 3, marker 5) bit=32, SCI_MARKERGET(line 3)=32 (previous mask was 1)
PASS  6 annotation round-trip, SCI_ANNOTATIONGETTEXT returns the same string - set="npp spike annotation", got="npp spike annotation" (length 20)
PASS  7 SCI_TEXTWIDTH(STYLE_LINENUMBER, "_9999") > 0 - width=40 pixels
INFO  SCI_GETLEXERLANGUAGE="cpp" (length 3)
PASS  0 failure(s)
```

Window mode (the widget in a realized GTK window):

```
$ timeout 8 stdbuf -oL ./npp_spike sample.cpp
INFO  applied 2 keyword list(s) from .../langs.model.xml
INFO  applied 5 global styles and 28 lexer styles from .../stylers.model.xml
INFO  window realized=1 visible=1, Scintilla widget realized=1
(exit 124 = the timeout killed the still-running GUI)
```

## API facts that had to be read out of the source

* **The GTK widget has no GObject properties.** `SCINTILLA_TYPE_OBJECT` is the GType
  `"ScintillaObject"`, registered as a `GtkContainer` subclass
  (`scintilla/gtk/ScintillaGTK.cxx:3199-3233`). Scintilla itself creates it with
  `g_object_new(scintilla_get_type(), nullptr)` (`scintilla/gtk/ScintillaGTK.cxx:3335`), so
  the spike does exactly that.
* **`scintilla/include/ScintillaWidget.h` is `#if defined(GTK)`-guarded** and uses
  `uptr_t`/`sptr_t` unqualified, so it needs `-DGTK`, `gtk.h` first, `ScintillaTypes.h`
  and `using namespace Scintilla;` before it; `SCNotification` comes from `Scintilla.h`.
* **Colour layout is COLORREF == "IP RGB" (0x00BBGGRR).** `SCI_STYLESETFORE` stores
  `ColourRGBA::FromIpRGB(lParam)` (`scintilla/src/Editor.cxx:6051-6055`,
  `scintilla/src/Geometry.h:184-213`), `SCI_STYLEGETFORE` returns `OpaqueRGB()`
  (`scintilla/src/Editor.cxx:6127-6128`). The XML stores `RRGGBB`, so the parsed value is
  byte-swapped exactly like Notepad++ does (`PowerEditor/src/Parameters.cpp:5497-5508`):
  `fgColor="0000FF"` → `0x00FF0000` (blue).
* **`fontStyle` bit order (Notepad++'s, not GTK's):**
  `1 = bold`, `2 = italic`, `4 = underline`
  (`PowerEditor/src/MISC/Common/NppConstants.h:305-310`). Notepad++ applies it as
  `fontStyle & FONTSTYLE_BOLD` / `& FONTSTYLE_ITALIC` / `& FONTSTYLE_UNDERLINE`
  (`PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:887-893`); the spike mirrors
  that line for line.
* **Predefined style ids** (`scintilla/include/Scintilla.h:216-224`): `STYLE_DEFAULT` 32,
  `STYLE_LINENUMBER` 33, `STYLE_BRACELIGHT` 34, `STYLE_BRACEBAD` 35, `STYLE_CONTROLCHAR` 36,
  `STYLE_INDENTGUIDE` 37, `STYLE_CALLTIP` 38, `STYLE_FOLDDISPLAYTEXT` 39.
  The `<GlobalStyles>` entries that map onto them are the ones with `styleID` 32, 33, 34, 35
  and 37 — 5 styles are applied by the spike.
* **The Lexilla C++ lexer has no built-in keyword list.** `LexerCPP::WordListSet()`
  (`lexilla/lexers/LexCPP.cxx:787-800`) fills word list 0 (`keywords`), and the identifier
  handler only turns a word into `SCE_C_WORD` when that list contains it
  (`lexilla/lexers/LexCPP.cxx:1032-1040`). The host has to supply the keywords with
  `SCI_SETKEYWORDS`, which is what Notepad++ does
  (`PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:1270-1276`, word list 0 =
  instruction words, 1 = type words, 3 = global classes). The spike reads the `cpp` keyword
  lists from `PowerEditor/src/langs.model.xml` and sends them the same way.
  **Without them `return` is styled `SCE_C_IDENTIFIER` (11), not `SCE_C_WORD` (5).**
* **Notepad++'s style ids for `cpp` are the generic `SCE_C_*` ids**
  (`lexilla/include/SciLexer.h:184-211`): `INSTRUCTION WORD` = 5 = `SCE_C_WORD`,
  `TYPE WORD` = 16 = `SCE_C_WORD2`, `DEFAULT` = 11 = `SCE_C_IDENTIFIER`.
* **`SCI_SETILEXER` transfers ownership.** `scintilla/src/ScintillaBase.cxx:1060-1063` calls
  `DocumentLexState()->SetInstance(...)`, which stores the `ILexer5*` in a
  `unique_ptr` with a `LexerReleaser` that calls `ILexer5::Release()`
  (`scintilla/src/Document.h:243-256`). The caller must **not** delete the lexer.
* **`SCI_MARKERADD` returns the previous marker mask of the line**, not the bit it set
  (`scintilla/src/Document.cxx:462-470`), so the bit has to be checked against
  `SCI_MARKERGET`.
* **Colourising has to be forced** with `SCI_COLOURISE` outside the GTK main loop: the
  GTK backend colours in its idle handler.

## Environment notes

* GDK picks the **Wayland** backend here (session is `niri`), so X11 tools (`xwd`,
  `xwininfo`) do not see the window even though it is realized and visible. The window
  mode was therefore verified through the widget/window state printed above and by letting
  the app run until the timeout killed it.
* `DISPLAY=:0` is XWayland; `gtk_init_check()` succeeds, so font metrics (`SCI_TEXTWIDTH`)
  work.

## Known gaps (not part of P0)

* The `<GlobalStyles>` entries with `styleID` 0/24/25/29/31 are *not* applied: Notepad++
  routes them to dedicated features (current line, find mark, markers), not to a
  `STYLE_*` id.
* `fontName="Courier New"` from the model file is passed to Scintilla as-is; Notepad++
  checks the font list first (`ScintillaEditView.cpp:873-882`), Pango falls back silently.
* Only the `cpp` lexer is exercised.

---

## Correction (P1, supersedes the "work-arounds" section above)

The two build work-arounds described above are **gone**: the vendored trees are no longer pristine.
`scintilla/include/Sci_Position.h` now includes `<stdint.h>`, and `lexilla/lexers/LexUser.cxx` no longer
includes `<windows.h>` (its `_itoa` calls became a portable helper). `port/spike/p0/compat/windows.h` was
deleted, and the Makefile injects neither `-include cstdint` nor `-I compat`.

`make -C lexilla/src` and `make -C scintilla/gtk GTK3=1` now succeed from clean with no extra flags.
Both divergences are documented, with their upstream disposition, in `port/patches/README.md`.

Assertion 8 was added: it loads the Notepad++ `user` (UDL) lexer and proves it colours a configured UDL.
