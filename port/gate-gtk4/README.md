# GTK4 gate for the native Linux port of Notepad++

**Question answered:** can the Notepad++ Linux port move from the vendored GTK3 Scintilla
backend to a GTK4 backend without losing functionality?

**Answer: not yet.** The GTK4 backend passes 8 of the 10 gate checks. Drag and drop (check 8)
is **not implemented at all** in the GTK4 port, which is a functional regression against the
GTK3 backend that this tree ships. Everything else that was probed works, including the
runtime Lexilla `ILexer5` lexer, Notepad++'s own colour model, IME wiring, accessibility and
a 1 GB document.

Everything in this directory is self-contained: the third-party backend and the Lexilla
library are cloned/built in `/tmp`, only the gate program and this report live in the repo.
No tracked file of the Notepad++ tree is modified by this gate.

---

## 1. Environment

| item | observation | command |
|---|---|---|
| GTK4 development files | **present**, version **4.18.6** | `pkg-config --modversion gtk4` |
| GTK4 headers | present at `/usr/include/gtk-4.0` | `ls -d /usr/include/gtk-4.0` |
| compiler | g++ (Debian 14.2.0-19) | `g++ --version` |
| session | Wayland, compositor `niri` (`WAYLAND_DISPLAY=wayland-1`); `Xvfb` not installed | `echo $WAYLAND_DISPLAY` |
| `/tmp` | **tmpfs** (7.8 GiB) — a 1 GB file there occupies 1 GB of RAM | `df -h /tmp` |
| RAM | 15.9 GiB total, ~4.2-6.0 GiB available during the runs | `free -m` |
| `/usr/bin/time` | **not installed** (`/usr/bin/time`, `/bin/time` missing) | `ls /usr/bin/time` |

Because `/usr/bin/time` does not exist, peak RSS is measured **inside** the gate program from
`/proc/self/status` `VmHWM` (the kernel's peak resident set size), and wall time from
`clock_gettime(CLOCK_MONOTONIC)`. This is the only deviation from the requested tooling.

GUI runs are always under `timeout`, and window realisation is proven from widget/window
state inside the program (`realized=1, mapped=1, visible=1`) — no `xwd`/`xwininfo` needed.

## 2. The backend that was used

Preference order from the task was followed; the **first** candidate existed and was used.

| item | value |
|---|---|
| repository | `https://github.com/bugaevc/scintilla` |
| branch | `gtk4` (the repository's default branch; `origin/HEAD -> origin/gtk4`) |
| commit | `3ba9b8f09851b60180ce57ee908c6eb57c751368` ("ScintillaDemo: Tiny improvements", 2025-11-14) |
| commit that introduced the port | `802ae182` "Add the initial GTK 4 port" (2025-11-13) |
| license | `License.txt` — "Permission to use, copy, modify, and distribute this software and its documentation for any purpose and without fee is hereby granted…" (the same permissive license the vendored `scintilla/` and `lexilla/` trees use) |
| Scintilla version of the port | **5.5.8** (`version.txt` = 558) — the tree's vendored Scintilla is **5.7.0** |
| build system | `scintilla/gtk4/makefile` (documented in the repository `README`: "cd scintilla/gtk4 && make") |
| clone location | `/tmp/gtk4-gate/scintilla-bugaevc` |

### Build

```bash
git clone --branch gtk4 https://github.com/bugaevc/scintilla /tmp/gtk4-gate/scintilla-bugaevc
make -C /tmp/gtk4-gate/scintilla-bugaevc/gtk4 shared
```

* **exit code 0** (log: `/tmp/gtk4-gate/build-shared.log`)
* artifact: `/tmp/gtk4-gate/scintilla-bugaevc/bin/libscintilla.so`, 1 735 440 bytes,
  142 exported `T` symbols including `scintilla_view_get_type`, `scintilla_view_new`,
  `scintilla_view_send_message`, `scintilla_view_set_lexer`.
* The makefile's default target `all` also wants `Scintilla-5.gir` / `scintilla.vapi`; the
  tools for those (`g-ir-scanner`, `vapigen`, `gi-docgen`) are **not installed** here, so the
  `shared` target was used. The GObject introspection files are irrelevant for a C++ port.

Reproduce with `make backend` in this directory (verified: exit code 0).

## 3. Lexilla

The task stated that a usable Lexilla build exists at `lexilla/bin/liblexilla.so`. **It does
not**: `lexilla/bin/` contains only `empty.txt`. The vendored tree was therefore **copied**
to `/tmp/gtk4-gate/lexilla-560` (the vendored tree itself is not touched) and built there:

```bash
cp -a lexilla /tmp/gtk4-gate/lexilla-560
make -C /tmp/gtk4-gate/lexilla-560/src SCINTILLA_INCLUDE=<repo>/scintilla/include \
     CXXFLAGS="-include cstdint -I <repo>/port/gate-gtk4/compat"
```

* **exit code 0** (log: `/tmp/gtk4-gate/build-lexilla2.log`)
* artifact: `/tmp/gtk4-gate/lexilla-560/bin/liblexilla.so`, 3 248 352 bytes, exports
  `CreateLexer` (`nm -D … | grep CreateLexer` → `000000000002b370 T CreateLexer`).

Two work-arounds are needed and are worth knowing for the real port:

1. `lexilla/lexers/LexUser.cxx` includes `<windows.h>` although it uses no Win32 API; the
   shim in `port/gate-gtk4/compat/windows.h` (same trick as the GTK3 spike) replaces
   `_itoa()`.
2. Lexilla 5.6.0 has to be compiled against the **Scintilla 5.7.0** headers of this tree:
   `lexers/LexSearchResult.cxx` uses `SearchResultMarkings`, which does not exist in
   Scintilla 5.5.8. Compiling Lexilla against the GTK4 port's own 5.5.8 headers fails with
   *"'SearchResultMarkings' was not declared in this scope"*. `SCINTILLA_INCLUDE` is
   therefore pointed at the tree's `scintilla/include`.

Reproduce with `make lexilla` (verified: exit code 0, also from a fresh directory).

## 4. The gate program

* `port/gate-gtk4/main.cpp` — the gate program
* `port/gate-gtk4/Makefile` — drives the third-party builds and the gate program
* `port/gate-gtk4/compat/windows.h` — Lexilla build shim (not part of any third-party tree)
* `port/gate-gtk4/compile_flags.txt`, `port/gate-gtk4/compile_commands.json` — editor/IDE
  flag files for this directory only

Build: `make` → **exit code 0**, no compiler warnings with `-Wall -Wextra`.

The GTK3 widget API of the vendored tree (`ScintillaObject`, `SCINTILLA_OBJECT`,
`scintilla_object_send_message`) does **not** exist in the GTK4 port. The port exposes a
GObject widget `ScintillaView` (`gtk4/ScintillaView.h`) with the generic message funnel
`scintilla_view_send_message()` and the lexer setter `scintilla_view_set_lexer()`; the gate
drives everything through those.

**GObject properties:** unlike GTK3 (0 properties, so `g_object_new(TYPE, NULL)` is
mandatory), the GTK4 port installs 62 properties on `ScintillaView`
(`gtk4/ScintillaView.cxx:1848 g_object_class_install_properties`), among them
`im-module`, `input-hints`, `input-purpose`, `editable`, `tab-width`, `eol-filled`,
`lexer-id`, `modified`, `overtype`, `search-flags`, `caret-style`, `caret-sticky`,
`document`, `wrap-mode`, `eol-annotation-visible`, `automatic-fold`, `fold-flags`,
`multiple-selection`. Observed at runtime with `g_object_class_list_properties()`.

## 5. Results

Command for checks 1-9:

```bash
timeout 180 /tmp/gtk4-gate/gate-build/gtk4_gate --checks
```

Command for check 10:

```bash
timeout 600 /tmp/gtk4-gate/gate-build/gtk4_gate --make-big-file <file> 1000000000
timeout 900 /tmp/gtk4-gate/gate-build/gtk4_gate --large-file <file>
```

| # | check | verdict |
|---|---|---|
| 1 | widget + text | **PASS** |
| 2 | lexing (Lexilla `ILexer5` at run time) | **PASS** |
| 3 | margin + markers | **PASS** |
| 4 | annotations | **PASS** |
| 5 | Notepad++ colours from `stylers.model.xml` | **PASS** |
| 6 | keyboard input / IME | **NOT-TESTABLE** |
| 7 | accessibility | **PASS** |
| 8 | drag and drop | **FAIL** |
| 9 | clipboard | **PASS** |
| 10 | ~1 GB file | **PASS** |

### 1. Widget + text — PASS

```text
INFO    widget type=ScintillaView, realized=1, mapped=1, visible=1, can-focus=1
PASS  1  widget constructs, text loads, SCI_GETLENGTH matches :: SCI_GETLENGTH=40,
          scintilla_view_get_text_length=40, byte length of the loaded text=40,
          widget type=ScintillaView
```

The widget is created with `scintilla_view_new()` (`g_object_new(SCINTILLA_TYPE_VIEW, NULL)`,
`gtk4/ScintillaView.cxx:2050-2052`), placed in a `GtkApplicationWindow`, and the program
waits until `gtk_widget_get_mapped()`/`gtk_widget_get_realized()` are true before asserting.
`SCI_SETTEXT` + `SCI_GETLENGTH` round-trips exactly.

### 2. Lexing — PASS

```text
PASS  2  Lexilla ILexer5 loads at run time, keyword gets a non-default style ::
          CreateLexer("cpp") -> SCI_GETLEXER=3 (SCLEX_CPP=3), 2 keyword list(s) applied with
          SCI_SETKEYWORDS, byte 14 ("return"): SCI_GETSTYLEAT=5 = SCE_C_WORD=5 (non-default)
```

The Lexilla lexer **can** be loaded at run time: `CreateLexer("cpp")` (exported by
`liblexilla.so`) is handed to the widget with `scintilla_view_set_lexer()`, which forwards
`SCI_SETILEXER` (4033, `Message::SetILexer`, `gtk4/ScintillaView.cxx:1578-1583`). `SCI_GETLEXER`
then reports `SCLEX_CPP` (3).

As in Notepad++, the keyword lists are handed over with `SCI_SETKEYWORDS` (the Lexilla C++
lexer has none of its own): 2 lists (`instre1`, `type1`) are taken from
`PowerEditor/src/langs.model.xml` (`<Language name="cpp">`). `SCI_COLOURISE` then gives the
word `return` at byte offset 14 the style `SCE_C_WORD` (5) — a non-default style at a known
byte offset.

### 3. Marginal + markers — PASS

```text
PASS  3  number margin + SCI_MARKERADD / SCI_MARKERGET round-trip ::
          SCI_GETMARGINTYPEN(0)=1 (SC_MARGIN_NUMBER=1), SCI_MARKERADD(line 3, marker 5)
          previous mask=1, SCI_MARKERGET(line 3)=32 bit5=32 set
```

### 4. Annotations — PASS

```text
PASS  4  SCI_ANNOTATIONSETTEXT / SCI_ANNOTATIONGETTEXT round-trip ::
          set="npp gtk4 gate annotation", SCI_ANNOTATIONGETTEXT returned
          "npp gtk4 gate annotation" (length 24)
```

### 5. Colours from Notepad++'s own model — PASS

```text
PASS  5  Notepad++ stylers.model.xml colours reach SCI_STYLEGETFORE ::
          5 GlobalStyles + 28 cpp styles applied;
          SCI_STYLEGETFORE(SCE_C_WORD=5)=16711680 (0x00FF0000) == XML fgColor of WordsStyle
          "INSTRUCTION WORD"=16711680 (0x00FF0000);
          SCI_STYLEGETFORE(STYLE_DEFAULT)=0 (0x00000000), XML fgColor=0 (0x00000000)
```

`PowerEditor/src/stylers.model.xml` is parsed read-only by the gate (53 `GlobalStyles`
entries, 93 lexer sets). The colour conversion mirrors Notepad++'s own
`hexStrVal()` + `RGB()` layout (`PowerEditor/src/Parameters.cpp:5497-5508`): the XML hex is
read as `0x00BBGGRR`, red → bits 0-7, green → bits 8-15, blue → bits 16-23, which is
exactly Scintilla's "IP RGB" layout, so the value is handed to Scintilla unchanged. The
`fontStyle` bit order is Notepad++'s (`1`=bold, `2`=italic, `4`=underline,
`PowerEditor/src/MISC/Common/NppConstants.h:305-310`) and is applied with
`SCI_STYLESETBOLD/ITALIC/UNDERLINE`.

`SCI_STYLEGETFORE(SCE_C_WORD)` returns `0x00FF0000` = 16 711 680, bit-for-bit the XML
`fgColor` of the `cpp` lexer's `INSTRUCTION WORD` `WordsStyle` (`fgColor="0000FF"` in
COLORREF = pure red). The `GlobalStyles` default foreground matches too.

### 6. Keyboard input / IME — NOT-TESTABLE

```text
NOT-TESTABLE  6  widget takes part in GTK4 input-method machinery ::
          no ibus round-trip attempted (out of scope); static evidence: GtkIMContext
          *im_context member (gtk4/ScintillaView.cxx:18), gtk_im_context_set_client_widget
          (gtk4/ScintillaView.cxx:420), gtk_event_controller_key_set_im_context
          (gtk4/ScintillaView.cxx:450), gtk_im_context_reset (gtk4/ScintillaView.cxx:913);
          programmatic evidence: scintilla_view_set_input_hints(5) ->
          scintilla_view_get_input_hints()=5 (read back through the IM context),
          input-purpose=0, gtk_widget_get_can_focus=TRUE
```

**Not claimed as a pass.** A real ibus round-trip is out of scope, so the verdict stays
NOT-TESTABLE. The evidence is that the widget *does* take part in GTK4's input-method
machinery:

* `GtkIMContext *im_context;` is a member of the widget — `gtk4/ScintillaView.cxx:18`
* `gtk_im_context_set_client_widget(view->im_context, widget)` — `gtk4/ScintillaView.cxx:420`
  (and `nullptr` on destroy, line 431)
* `gtk_event_controller_key_set_im_context(GTK_EVENT_CONTROLLER_KEY(view->key_controller),
  editable ? view->im_context : nullptr)` — `gtk4/ScintillaView.cxx:450` (again at line 2013)
* `gtk_im_context_reset(view->im_context)` — `gtk4/ScintillaView.cxx:913`
* focus handling `gtk_im_context_focus_in/out` — `gtk4/ScintillaView.cxx:423, 431, 445, 860, 868`

Programmatically: the `input-hints`/`input-purpose` properties of `ScintillaView` are stored
*inside that IM context* (`gtk4/ScintillaView.cxx:2058-2090`,
`g_object_get(G_OBJECT(view->im_context), "input-hints", …)`), so the successful round-trip
`set_input_hints(5) -> get_input_hints() == 5` proves that a live `GtkIMContext` is attached
to the widget.

### 7. Accessibility — PASS

```text
PASS  7  widget implements the GTK4 GtkAccessible interface ::
          G_TYPE_CHECK_INSTANCE_TYPE(view, gtk_accessible_get_type())=TRUE (GtkWidget provides
          GtkAccessible in GTK4); the port additionally implements GtkAccessibleText
          (gtk4/ScintillaView.cxx:101-115, g_type_add_interface_static(GTK_TYPE_ACCESSIBLE_TEXT));
          accessible role=GTK_ACCESSIBLE_ROLE_TEXT_BOX; AT-SPI end-to-end is out of scope
```

`G_TYPE_CHECK_INSTANCE_TYPE(view, gtk_accessible_get_type())` is `TRUE` — but note that in
GTK4 *every* `GtkWidget` implements `GtkAccessible`, so this test alone proves little. The
meaningful result is that the port additionally implements the **`GtkAccessibleText`**
interface (`g_type_interface_peek(SCINTILLA_TYPE_VIEW, GTK_TYPE_ACCESSIBLE_TEXT)` is
non-NULL; `gtk4/ScintillaView.cxx:101-115` installs it with
`g_type_add_interface_static(type, GTK_TYPE_ACCESSIBLE_TEXT, &info)`), which provides
`get_contents`, `get_contents_at`, `get_caret_position`, `get_selection`, `get_extents`,
`get_offset`, `set_caret_position`, `set_selection` (`gtk4/ScintillaView.cxx:33-46, 181-190`).
The widget reports the accessible role `GTK_ACCESSIBLE_ROLE_TEXT_BOX` (not the default
`GENERIC`), which is the correct role for an editor.

AT-SPI end-to-end is out of scope, as agreed.

### 8. Drag and drop — FAIL

```text
FAIL  8  widget implements GTK4 drop-destination interface ::
          the widget has 0 attached controller(s), none of them a GtkDropTarget or a
          GtkDragSource; the widget class implements no GdkDragSource interface; the GTK4
          port implements no GtkDropTarget / GtkDragDest at all (no 'drag' identifier in
          gtk4/*.cxx / gtk4/*.h), while the GTK3 backend did
          (gtk/ScintillaGTK.cxx:671 gtk_drag_dest_set)
```

Checked programmatically:
* `gtk_widget_observe_controllers(view)` → the widget has **0** controllers, none of them a
  `GtkDropTarget` or a `GtkDragSource`. (In GTK4 the drop destination is a `GtkDropTarget`
  *controller*; `GtkDragDest` no longer exists.)
* `g_type_interface_peek(SCINTILLA_TYPE_VIEW, GTK_TYPE_DRAG_SOURCE)` → `NULL`, i.e. the
  widget class implements no `GdkDragSource` interface.

Checked in the source:
* `grep -rn -i "drag" gtk4/*.cxx gtk4/*.h` → **no match at all**. The port has no drop
  destination, no drag source and no file-drop handling.
* The GTK3 backend this tree ships *does*: `gtk_drag_dest_set(GTK_WIDGET(PWidget(wMain)), …)`
  at `scintilla/gtk/ScintillaGTK.cxx:671`.

This is a **functional regression** against the current backend, not merely a missing
convenience: opening a file by dropping it on the editor is a normal Notepad++ workflow.

### 9. Clipboard — PASS

```text
PASS  9  clipboard: SCI_COPY + selection round-trip + GdkClipboard round-trip ::
          SCI_SETSEL(21,36)+SCI_COPY, SCI_GETSELECTIONSTART=21 SCI_GETSELECTIONEND=36,
          SCI_GETTEXTRANGE -> "npp_probe_total"; GdkClipboard mime types=
          [text/plain;charset=utf-8] gtypes=[ScintillaSelectionText, gchararray];
          gdk_clipboard_read_text_async -> "npp_probe_total"
```

* Scintilla side: `SCI_SETSEL` + `SCI_COPY`, then the selection is read back
  (`SCI_GETSELECTIONSTART`=21, `SCI_GETSELECTIONEND`=36) and its text is
  `"npp_probe_total"`.
* GTK side: the backend puts the selection on the `GdkClipboard` as its own boxed type
  `ScintillaSelectionText`, but registers a **plain-text serializer** for it
  (`gdk_content_register_serializer(SCINTILLA_TYPE_SELECTION_TEXT,
  "text/plain;charset=utf-8", …)`, `gtk4/ScintillaGTK.cxx:195`), so the clipboard really
  carries `text/plain;charset=utf-8` — i.e. it interoperates with other applications.
  `gdk_clipboard_read_text_async()` returns `"npp_probe_total"`.

Note for the port: Scintilla 4 dropped `SCI_GETSELECTIONTEXT`; the selection text has to be
read with `SCI_GETSELECTIONSTART`/`SCI_GETSELECTIONEND` + `SCI_GETTEXTRANGE`.

### 10. ~1 GB file — PASS

Two runs, because `/tmp` is a **tmpfs** here: the 1 GB file itself occupies 1 GB of RAM,
which both slows the read down dramatically and shrinks the memory available to the
process.

**(a) file on a disk-backed filesystem (`/var/tmp`)**

```text
INFO    file=/var/tmp/npp-gate-big-1gb.txt size=1000000512 bytes, loaded=1000000512 bytes,
        SCI_GETLENGTH=1000000512, SCI_GETLINECOUNT=976564
INFO    load wall time=6.08 s, jump-to-last-line=0.000 s, total=7.77 s, peak RSS=3681212 kB (3595 MiB)
PASS   10  ~1 GB file loads, last line reachable, style at the end :: loaded 1000000512 bytes
        in 6.08 s, SCI_GETLENGTH=1000000512 == file size 1000000512,
        SCI_GOTOLINE(976563) -> SCI_GETCURRENTPOS=1000000512 SCI_LINEFROMPOSITION=976563,
        SCI_GETSTYLEAT(end)=0, SCI_GETSTYLEAT("return"@999999488)=5 (SCE_C_WORD=5),
        wall=7.77 s, peak RSS=3681212 kB (3595 MiB)
```

**(b) file in `/tmp` (tmpfs)**

```text
INFO    load wall time=41.29 s, jump-to-last-line=0.000 s, total=43.19 s, peak RSS=3680612 kB (3594 MiB)
PASS   10  … (same observations)
```

The file is loaded in 4 MiB chunks with `SCI_APPENDTEXT` (so the process never holds a
second full copy). Afterwards the last line is reached with `SCI_GOTOLINE(976563)`
(`SCI_LINEFROMPOSITION` = 976563 = the last line) and the style at the end of the document is
queried: with the Lexilla `cpp` lexer installed and the tail colourised, the `return`
keyword at byte 999 999 488 has style `SCE_C_WORD` (5) — a real lexer style, not the default
style 0.

**Scaling of peak RSS (same machine, same program):**

| file size | load wall time | peak RSS | factor |
|---|---|---|---|
| 64 MiB | 0.31 s | 313 MiB | 4.9x |
| 256 MiB | 1.45 s | 1 131 MiB | 4.4x |
| 512 MiB | 3.15 s | 2 180 MiB | 4.3x |
| 1 000 MB (disk) | 6.08 s | 3 595 MiB | 3.6x |
| 1 000 MB (tmpfs) | 41.29 s | 3 594 MiB | 3.6x |

So a 1 GB document needs ≈ 3.6 GiB of RAM in Scintilla and ≈ 6 s to load from disk. The
tmpfs case is 7x slower purely because reading the file competes with the process for RAM
(page reclaim). This is a budget item for the port, not a functional blocker.

## 6. API differences the port must absorb

Found while writing the gate; they apply to any code written against the GTK4 backend.

| API | Scintilla ≥ 4 behaviour | consequence |
|---|---|---|
| `SCI_GETTEXT` | `wParam` is the **number of characters**, `lParam` the destination buffer, and the text is always taken **from the start of the document** | reading a range needs `SCI_GETTEXTRANGE` (2162) with a `Sci_TextRange`; passing a length where a pointer is expected crashes (`SIGSEGV`) |
| `SCI_ADDTEXT` (2001) / `SCI_APPENDTEXT` (2282) | `wParam` = number of characters, `lParam` = **NUL terminated** text; `ADDTEXT` inserts at the **caret** | `ADDTEXT` with an unterminated buffer reads past the end and crashes; use `APPENDTEXT` to stream a file in |
| `SCI_GETSELECTIONTEXT` | **removed** | use `SCI_GETSELECTIONSTART`/`SCI_GETSELECTIONEND` + `SCI_GETTEXTRANGE` |
| widget type | `ScintillaView` (`scintilla_view_new()`), not `ScintillaObject` | the GTK3 `SCINTILLA_OBJECT()`/`scintilla_object_send_message()` glue does not exist |
| GObject properties | 62 properties instead of 0 | `g_object_new(SCINTILLA_TYPE_VIEW, NULL)` still works, but the widget is now configurable (editable, tab width, lexer id, document, …) |
| Scintilla version | the GTK4 port is **5.5.8**, the tree vendors **5.7.0** | the port lags two minor releases; a production port must either update the port or re-base the GTK4 backend onto 5.7.0 |

## 7. Recommendation

**GTK4 does not reach parity for this port yet.** The single failing check is **check 8
(drag and drop)**, which is a functional regression against the GTK3 backend this tree ships
— the GTK4 port has no drop-target code at all. Severity order:

1. **Check 8 — drag and drop missing** (blocking for parity). The GTK4 port needs a
   `GtkDropTarget` controller plus a `GtkDragSource`/`GdkDragSource` implementation to
   restore "drop a file on the editor". The GTK3 equivalent is
   `scintilla/gtk/ScintillaGTK.cxx:671`.
2. **Check 6 — IME not verified end-to-end** (residual risk, not a failure). The static and
   programmatic evidence is strong, but an ibus round-trip on a real session is still
   required before shipping.
3. **Scintilla version drift 5.5.8 vs 5.7.0** (maintenance risk). The GTK4 port must be
   re-based onto the tree's Scintilla 5.7.0, otherwise the port carries two releases of
   divergence from the vendored tree (and Lexilla 5.6.0 already refuses to compile against
   5.5.8 headers — see §3).

Everything else the gate probed — the widget, the run-time Lexilla `ILexer5`, margins and
markers, annotations, Notepad++'s own colour model, accessibility (with the correct
`TEXT_BOX` role) and the clipboard (with working `text/plain` interop) — behaves exactly as
the GTK3 backend does, and a 1 GB document loads in ~6 s using ~3.6 GiB of RAM.

### Files

* `port/gate-gtk4/main.cpp` — the gate program
* `port/gate-gtk4/Makefile` — `make backend | lexilla | checks | bigfile | large | all-checks`
* `port/gate-gtk4/compat/windows.h` — Lexilla `<windows.h>`/`_itoa` shim
* `port/gate-gtk4/compile_flags.txt`, `port/gate-gtk4/compile_commands.json` — editor flags

### Scratch left outside the repository (for cleanup)

* `/tmp/gtk4-gate/` — the whole build tree: the cloned backend, the Lexilla copies
  (`lexilla-560`, `lexilla-verify`), the gate build (`gate-build/`), the log files and the
  test files `big-1gb.txt`, `small-64mb.txt`
* `/var/tmp/npp-gate-big-1gb.txt` — the 1 GB test file (1 000 000 512 bytes) used for check 10
