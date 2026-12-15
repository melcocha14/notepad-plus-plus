# Native Linux port of Notepad++ — engineering plan

Scope: a native ELF application, no Wine at runtime, reusing Notepad++'s own source (GPLv3).
Baseline analyzed: fresh shallow clone of `github.com/notepad-plus-plus/notepad-plus-plus` under
`upstream/notepad-plus-plus` (Scintilla 5.7.0, Lexilla 5.6.0).

---

## 1. What the code actually is (measured, not guessed)

| Fact | Value | Evidence |
| --- | --- | --- |
| App C/C++ LOC (`PowerEditor/src`) | 160,518 (cpp 134,447 + h 26,071), 123 `.cpp`, 162 `.h` | counted |
| `WinControls/` (the Win32 widget toolkit) | 53,872 LOC = 34% of the app | dir sum |
| Resources | 26 `.rc`, 69 `DIALOG` templates, 1 `MENU` with 584 `MENUITEM`, 0 `ACCELERATORS` | `PowerEditor/src/*.rc`, `Notepad_plus.rc:443` |
| Win32 message surface | `SendMessage/PostMessage` 885 call sites, 139 distinct `WM_*`, 33 custom `WM_*` | grep |
| Window classes | 53 `CreateWindowEx`, 6 `RegisterClassEx` | grep |
| GDI | 419 font/bitmap/brush/DC call sites | grep |
| comctl32 | `ListView_*` 173, `TB_*` 119, `TreeView_*` 43 | grep |
| Registry | 49 `Reg*` call sites; `SHGetFolderPath` only 1 | `MISC/RegExt/regExtDlg.cpp`, `Parameters.cpp:1272` |
| Clipboard | 63 call sites | grep |
| Wide-char density (measured, N++-owned only) | **8,435** wide tokens: 1,612 `wchar_t`, 2,064 `wstring`, 4,594 `L"` , 165 `L'` (3,676 excluding literals) over 236 files / 137,957 lines | counted |
| Wide strings that are only Win32 API currency | 4,146 call sites (3,953 TCHAR-generic + 193 explicit `…W`); they disappear with the UI rewrite | counted |
| Wide declarations that are real model state | 618 in headers (`Parameters.h` 62, `Buffer.h`, `lastRecentFileList.h`, `shortcut`) | counted |
| Wide↔UTF-8 seam actually needed | **11 functions** in `ScintillaEditView.cpp` + 8 conversion helpers behind 261 call sites | counted |
| Backslash path literals | **6** (paths are already abstracted) | grep |
| `#include <windows.h>` | 167 files in `PowerEditor/src` | grep |
| Plugins API | 118 `NPPM_*` + 12 `RUNCOMMAND_USER` ids = 130; 33 `NPPN_*`; all built on `WM_USER+1000`; `NppData` carries 3 `HWND` | `MISC/PluginsManager/Notepad_plus_msgs.h:53`, `PluginInterface.h:30-35` |
| Scintilla/Lexilla | vendored **unpatched** copies (only `SCI_OWNREGEX` + boost-regex wiring in `boostregex/nppSpecifics.mak`); `win32/`, `gtk/`, `cocoa/`, `qt/` platform layers all present | verified |
| Threads | 5 (`TextTroller`, `TextPlayer`, `backupDocument`, `monitorFileOnChange`, `ReadDirectoryChanges`); `std::mutex` 37, `CRITICAL_SECTION` 0 | `Notepad_plus.cpp:8412,8651,8968,9229` |
| Build | MSBuild (`notepadPlus.vcxproj`, v143/v145, Win32/x64/ARM64) + MinGW makefile; one Windows-only `CMakeLists.txt`; no `.sln` in tree; no Meson | `PowerEditor/visual.net/`, `PowerEditor/gcc/makefile` |
| Tests | none | verified |
| Dark mode / DPI / theming | `NppDarkMode.cpp` 5,085 + `dpiManagerV2` + `IatHook` + `UAHMenuBar` | `PowerEditor/src/` |

### Consequences of those numbers

1. **The engine is free.** Scintilla 5.7.0 + Lexilla 5.6.0 ship their own GTK/Cocoa/Qt platform layers and
   N++ has *not* patched Scintilla's core (no `.patch`, no `#ifdef NOTEPADPLUS`, no private `SCI_*`).
   All 147 `SCI_*` constants N++ uses exist in upstream Scintilla. So the hardest-to-clone component
   (the editor widget + 100+ lexers) is already portable C++ — it just isn't the build that N++ compiles.
2. **The UI is the port.** `WinControls/` (34%) + the message pump + `.rc` resources are what must be
   rebuilt. Everything else (`Parameters.cpp` 9,608, buffer model, `NppIO.cpp`, UDL/langs/stylers XML,
   session XML, `shortcut.xml`, localization XML) is data/logic that survives.
3. **~10–15k LOC should be deleted, not ported**: `NppDarkMode`, `dpiManagerV2`, `IatHook`, `UAHMenuBar`,
   `ReadDirectoryChanges`, `WinGUp` updater, registry shell integration. GTK/XDG/inotify/distro replace them.
4. **Command IDs are the reuse lever.** N++ dispatches commands through `NppBigSwitch.cpp` (4,687) and
   `NppCommands.cpp` (4,661) on numeric IDs from `menuCmdID.h`, and the menu text lives in one `.rc`
   resource with 584 items. If the GTK menu is *generated* from that `.rc` at build time preserving IDs,
   ~9.3k LOC of command logic ports with mechanical edits instead of a redesign.
5. **The message bus is the second lever.** 885 `SendMessage`s and 139 `WM_*` are the app's nervous
   system. Don't redesign it into signals first — implement a small in-process
   `npp::MessagePort::send(target, msg, w, l)` dispatch table so `WndProc` bodies translate 1:1, and
   refactor to native callbacks only where a widget forces it.

---

## 2. Porting strategies (choose one before writing code)

| | A. GTK shell over Scintilla GTK | B. Qt6 shell over QScintilla | C. Winelib (compile the Win32 source to ELF) | D. Own win32/comctl32 shim over GTK |
| --- | --- | --- | --- | --- |
| Reuses N++ engine as-is | yes (vendored Scintilla+Lexilla) | no (QScintilla, different version/lexer loading) | yes | yes |
| Runtime dependency | GTK | Qt | **libwine** | GTK + your shim |
| Truly native | yes | yes | ELF, but Wine implemented Win32 inside your process | yes |
| Shell LOC to rewrite | ~54k mapped to GTK widgets | ~54k rewritten to Qt, plus losing ID/message semantics | ~0 to start | ~0 to start, but you now own a mini-Windows |
| Long-term cost | medium: widget mapping is boring, finishing is finite | high: rewrite the shell *and* re-derive engine glue | **very high**: you maintain a Win32 emulator, debug two event loops, still linked to Wine | highest: same as C but nobody upstreams the shim |
| Time to first window | ~2–4 weeks (spike) | ~3–5 weeks | ~1–2 weeks | ~4–8 weeks |
| Verdict | **recommended** | legitimate, but that is *reimplementation* (Notepad Next / LinuxPad++), not a port | rejected: contradicts "no Wine" | only as a throwaway bootstrap |

Note on prior art: `dail8859/NotepadNext` (Qt, alive), `notepadqq` (Qt, **unmaintained**, removed from
Debian), `mixelpixx/notepad-plus-plus-linux`, `nextpad-plus-plus/nextpad-plus-plus-linux`,
`lord3nd3r/notepad-plus-plus` (GTK3 claim) all exist. None is a maintained *port of the N++ source*;
they are clones. Treat them as references for UI mapping, not as a base.

### Language: C++ (C++17, as upstream) — decided

Not a language preference; it is arithmetic on what is being reused.

- The ~106k LOC worth keeping (`Parameters` 9.6k, `NppIO` 3k, `Buffer`, document model, UDL, config XML,
  localization, `langs.model.xml`, sessions, shortcut map) are **C++**. Moving to Rust or Go does not
  translate them: it discards and rewrites them.
- Cost equation: C++ = rewrite 54k (UI only). Rust/Go = rewrite 160k plus a binding.
- **Decisive fact:** Lexilla exposes no C API — `CreateLexer()` returns `ILexer5*`, a C++ interface with
  a vtable. Any Rust/Go host must compile a C++ shim around it, so C++ stays in the build anyway and a
  second language is added *on top of* the code being ported.
- Upstream keeps improving those 106k LOC every release; with an FFI boundary none of that reaches a
  Rust/Go port.
- **Go:** unsuitable here. `cgo` + GObject + a C++ vtable is the worst crossing of the three, and the
  language's strengths are CLI/services. **C (plain):** not a migration toward anything; the existing
  code is already C++ and a 54k-LOC GUI shell in C in 2026 is a regression.
- **Where Rust does fit:** thin, additive, clean C-ABI components — a file indexer for *Find in Project*,
  an out-of-process (sandboxed) plugin host, or a regex replacement for boost-regex on Linux. Additive
  only; never the base.
- If a Rust implementation of an editor is the actual goal, that is a **clone** (gtk-rs + the Scintilla GTK
  widget + a Lexilla C++ shim), not a port: it forfeits config/UDL/session/localization compatibility and
  turns a 4–6 month MVP into 12–24 months.

### Toolkit: GTK3 now, GTK4-ready boundary — decided

GTK4 remains attractive (live toolkit, `libadwaita`, Wayland/HiDPI, and `GMenu` is *data*, which suits the
`.rc` menu transpiler better than GTK3's widget tree). It is not the first target because of one fact:
**the Scintilla 5.7.0 tree this project compiles ships only `gtk/`**; the two GTK4 backends are community
ports and neither reaches parity with GTK3 on IME, accessibility, drag-and-drop, clipboard and
annotations. Adding an immature editor backend on top of an already enormous UI migration is the classic
way this kind of project stalls.

Every Scintilla and widget touch therefore goes through `platform/gtk/` (one adapter layer), so a GTK4
move later is a contained 4–8 week project instead of a second rewrite. P0 still runs the GTK4 gate so
the decision stays evidence-based.

---

## 3. Target architecture

```
GTK window (GtkApplication, GtkHeaderBar/AdwToolbarView)
├── Menu bar / context menus ── generated from Notepad_plus.rc (IDs preserved) at build time
├── ToolBar ── GtkBox of GtkToggleButton + N++ bitmaps (toolbarButtonsConf.xml kept)
├── Paned / dock area ── GtkPaned + custom container (floating/tear-off needs custom code)
│   ├── DocTabView ── GtkNotebook (tear-off + detach = custom)
│   ├── ScintillaEditView ── ScintillaView (Scintilla GTK) + N++ styles/lexers
│   └── Dock panels ── Plugins, FunctionList, Project, DocumentMap, ClipboardHistory…
├── StatusBar ── GtkLabel set
└── platform/ (new, replaces win32)
    ├── paths (XDG: ~/.config/notepad++ , XDG_DATA_HOME) ─ replaces registry
    ├── files (UTF-8 <-> UTF-16 seam, atomic save)
    ├── clipboard, drag&drop (GtkDropTarget), spawn (GtkSubprocess), notifications
    ├── file watch (inotify) — replaces ReadDirectoryChanges (106+173 LOC)
    ├── message port (SendMessage/dispatch-table shim for WM_/NPPM_)
    └── dialogs (69 .rc templates -> GTK/Blueprint, 8 by hand)
```

Locked: C++17, GTK3 behind `platform/gtk/`, MVP scope, fork with a `linux` branch (see §7).
Still open at P0: `wchar_t` policy, dock container, plugin ABI (out of v1 scope).

---

## 4. Phases, exit criteria, effort

Estimates are for **one senior developer full-time**, and they are honest, not optimistic.

### P0 — Feasibility spike ✅ GTK3 gate PASS (GTK4 gate blocked)

Run with the upstream makefiles (not CMake — that is a P1 deliverable, and using their own build first
proves the vendored trees build unmodified): `make -C lexilla/src`, `make -C scintilla/gtk GTK3=1`.
Note `GTK3=1` is mandatory: the makefile defaults to GTK+ 2 and fails with `glib.h: No such file`.

Built and verified in `port/spike/p0/` (`make && ./npp_spike --self-test` → **7/7 PASS**, exit 0):

| Assertion | Observed |
| --- | --- |
| widget constructed | `SCI_GETLENGTH`=1297 == fixture bytes |
| Lexilla lexer loaded at runtime | `CreateLexer("cpp")` + `SCI_SETILEXER` → `SCI_GETLEXER`=3=`SCLEX_CPP` |
| lexing really ran | byte 1011 (`return`) has style 5 = `SCE_C_WORD` |
| styling came from `stylers.model.xml` | `SCI_STYLEGETFORE(5)`=16711680 == XML `0000FF` |
| margin + marker | `SCI_MARKERGET(3)`=32 after `SCI_MARKERADD(3,5)` |
| annotations | `SCI_ANNOTATIONSETTEXT`/`GETTEXT` round-trip |
| line-number width | `SCI_TEXTWIDTH`=40 px |

Plus: `SCI_GETLEXERLANGUAGE` reports `cpp`, and the window realizes (`window realized=1 visible=1`).
The kill criterion did not fire: the GTK layer covers everything N++ needs that was tested.

**Facts the port must respect from day one** (all read out of the vendored source, not assumed):

- The Scintilla widget has **no GObject properties**: `SCINTILLA_TYPE_OBJECT` + `g_object_new(type, NULL)`
  (`scintilla/gtk/ScintillaGTK.cxx:3199-3235,3335`). `ScintillaWidget.h` needs `-DGTK`, `gtk.h` first,
  and `using namespace Scintilla` before inclusion.
- **Colours are COLORREF `0x00BBGGRR`**, so XML `RRGGBB` is byte-swapped exactly as
  `PowerEditor/src/Parameters.cpp:5497-5508` does (`scintilla/src/Geometry.h:184-213`).
- **`SCI_SETILEXER` takes ownership** of the `ILexer5` and will `Release()` it (`ScintillaBase.cxx:1060`,
  `Document.h:243-256`): never delete the lexer yourself.
- **Lexilla lexers ship no keyword lists.** Without `SCI_SETKEYWORDS` a keyword styles as
  `SCE_C_IDENTIFIER`, not `SCE_C_WORD` (`lexilla/lexers/LexCPP.cxx:787-800,1032-1040`). N++ feeds them
  from `langs.model.xml` (`ScintillaEditView.cpp:1270-1276`: list 0 = instruction words, 1 = type words,
  3 = global classes). Any port that forgets this produces a subtly unstyled editor.
- `fontStyle` bits are N++'s: **1=bold, 2=italic, 4=underline** (`MISC/Common/NppConstants.h:305-310`,
  applied at `ScintillaComponent/ScintillaEditView.cpp:887-893`).

- **`SCI_GETTEXT` changed signature in Scintilla ≥4**: it is *(length, buffer)* and always reads from position 0 —
  use `SCI_GETTEXTRANGE` for a range. `SCI_ADDTEXT`/`SCI_APPENDTEXT` take *(length, NUL-terminated text)* and
  `ADDTEXT` inserts at the caret. `SCI_GETSELECTIONTEXT` no longer exists. Notepad++'s 5.7.0 tree already
  follows these, but any code copied from older Scintilla examples will silently corrupt or crash.

**Two portability defects found in the vendored trees** — fixed in P1, both now in `port/patches/`
(see that directory's README for the diffs, the reasoning and the upstream disposition):

1. `scintilla/include/Sci_Position.h:12-21` uses `intptr_t` without `<cstdint>` → breaks on GCC 14.
2. `lexilla/lexers/LexUser.cxx:24` includes `<windows.h>` while using no Win32 API (only MSVC `_itoa`),
   and it cannot be excluded because `lexilla/src/Lexilla.cxx:182,340` registers `lmUserDefine`.
   The spike works around it with `port/spike/p0/compat/windows.h` on Lexilla's include path only.

**GTK4 gate: FAIL → GTK3 confirmed as the port's toolkit.** Not on distribution support — on backend parity.
Run against `bugaevc/scintilla` branch `gtk4` (commit `3ba9b8f0`), the only backend that built here
(`make -C gtk4 shared`, exit 0, `libscintilla.so` 1.7 MB):

| Check | Result |
| --- | --- |
| widget + text, dynamic Lexilla `ILexer5`, number margin + markers, annotations, colours from `stylers.model.xml`, clipboard (`GdkClipboard` `text/plain;charset=utf-8`) | **PASS** (5) |
| `GtkAccessibleText` + role `TEXT_BOX` | **PASS** |
| **drag and drop** | **FAIL** — zero drag references in the GTK4 backend, no `GtkDropTarget`/`GdkDragDest`; GTK3 has `gtk_drag_dest_set` (`scintilla/gtk/ScintillaGTK.cxx:671`). Opening a file by drop is core Notepad++ behaviour |
| IME | **NOT-TESTABLE** — `GtkIMContext` wiring exists (`gtk4/ScintillaView.cxx:18,420,450,913`) but no ibus round-trip |
| 1 GB file | PASS but 6.08 s load, peak RSS 3 595 MiB (~3.6× file size; 41 s from tmpfs) |

Decisive factor beyond the failure: **that backend is Scintilla 5.5.8 while the tree vendors 5.7.0**. Lexilla 5.6.0
refuses to build against 5.5.8 headers (`LexSearchResult.cxx` needs `SearchResultMarkings`). Choosing GTK4
would mean maintaining a third-party backend fork two minor versions behind, losing upstream fixes, and
owning drag-and-drop yourself — on top of `libadwaita` and `libpanel` not being installed here either.

The gate is reproducible: `make -C port/gate-gtk4 checks` (needs the backend cloned to `/tmp/gtk4-gate`).
Decision recorded: GTK3, with the `platform/gtk/` adapter boundary kept thin so a future GTK4 move stays a
contained project. Revisit only if upstream Scintilla ships its own GTK4 backend at 5.7+ parity.

Also noted for P2: large-file memory is ~3.6× file size (Scintilla's own behaviour), so a 1 GB file costs
3.5 GB RSS. Notepad++ has the same characteristic; do not treat it as a port regression, but do document it.


### P1 — Platform seam (2–3 weeks)
New `PowerEditor/src/platform/`; `npp_compat.h` replaces `<windows.h>` with hard-failing stubs so the
Win32 dependency becomes a *counter*. Port `Parameters` (9,608 LOC) to XDG, encoding seam (UTF-8 core),
clipboard, spawn, inotify watcher, single-instance.
**Do this in P1, even though no plugin loads yet:** introduce `npp_handle` (opaque, never a raw pointer to a
public struct) and route every `SendMessage(target, msg, w, l)` through `npp::MessagePort::send(...)` with
the numeric `WM_*`/`NPPM_*` values preserved. This is the plugin ABI skeleton; building it later means
re-editing 885 call sites plus every plugin-facing signature. Cost now: hours. Cost later: weeks.
**Exit:** `NppIO`, `Buffer`, `Parameters`, `Utf8_16`, `EncodingMapper`, `localization` compile and pass
file-level round-trips without any Win32 header. Burn-down metric = compile errors per module.

**Measured baseline (`port/tools/win32-burndown.sh`, 124 TUs, `-std=c++20`):**

| Module | Files | With ≥1 marker | `npp-port:` markers |
| --- | --- | --- | --- |
| `WinControls` | 53 | 51 | **1,408** (60% of all) |
| `ScintillaComponent` | 13 | 12 | 383 |
| `MISC` | 14 | 11 | 274 |
| root files (`Notepad_plus`, `NppCommands`, `winmain`…) | 15 | 7 | 259 |
| `DarkMode` | 1 | 1 | 12 |
| `uchardet` (26), `pugixml`, `platform` (new) | 28 | 0 | **0** |
| **Total** | **124** | **82** | **2,336** |

**P1 is closed.** The seven exit-set modules measure **0 errors / 0 markers**: `Utf8_16.cpp`,
`EncodingMapper.cpp`, `localization.cpp`, `Common.cpp`, `Buffer.cpp`, `NppIO.cpp`, `Parameters.cpp` — the
last one in commit `f1c2e5821`, which also made `Parameters.h` compile standalone for the first time and so
unblocked the 57 TUs that had been shadowing its types. 36 of the 124 TUs compile with no diagnostic at all
and the tree sits at 1,584 markers / 11,951 errors.

What P1 did NOT deliver, and P2 must: there is still no settings store. `platform/npp_settings` replaces the
registry (XDG locations, atomic writes, a format that round-trips) and is the first unit of P2; wiring it into
`Parameters` is the second. Every registry read today answers "no stored value".

Earlier runs of this table were measured at `-std=c++17` while the product builds at `stdcpp20`, which
counted product-legal C++20 as failures; the tool now uses the product standard and the "files that need a
newer standard" class reads 0. The first run at the wrong standard reported 2,355 markers / 17,411 errors /
29 clean; treat any older figure quoted elsewhere as superseded.

Read that table with its three caveats:

0. **The unit is names, not calls.** Measured while recabling `Common.cpp`: a `npp-port:` marker is emitted once per
   distinct API **name per translation unit**, not per call site. Removing four call sites of two names that are
   still used elsewhere in the same file does not change the count. So 2,336 means "API names coupled per TU,"
   not "Win32 call sites." The grep-based figures in §1 (885 `SendMessage`, 419 GDI sites) count call sites and
   are not comparable with this column.

1. **2,336 is a lower bound.** Nine files — `Notepad_plus.cpp`, `NppBigSwitch.cpp`, `NppCommands.cpp`,
   `Parameters.cpp`, `FindReplaceDlg.cpp`, `preferenceDlg.cpp`, `NppDarkMode.cpp` and two more — hit the
   `-fmax-errors=400` cap from their **headers alone**, so the compiler never parses their bodies and
   reports 0 markers for the most coupled files in the tree.
2. **The counter only sees calls it can name.** 87 further files fail on undeclared Windows *constants*
   (`WM_USER` 513, `USER_DEFAULT_SCREEN_DPI` 382, `TB_SETIMAGELIST` 276, `CP_UTF8` 226, `MB_OK` 151), which
   is coupling the marker deliberately does not count; and APIs resolved at run time via `GetProcAddress`
   (`dpiManagerV2.cpp`, `DarkMode/DarkMode.cpp`) are invisible to it entirely.

The actionable shape is still unambiguous and matches §1: **`WinControls` is 59% of the measurable surface
and 51 of its 53 files are coupled**, so the widget layer is the port. The 29 already-clean TUs
(`uchardet`, `pugixml`, the new `platform/`) are the portable core the port builds on, not work remaining.

Two include directories the MSVC project declares do not exist on disk: `PowerEditor/src/MISC/SysMsg` and
`PowerEditor/src/Win32Explr`. Resolve those before trusting a per-file error count in the modules that
include them.

### P2 — Editor core (3–5 weeks)
`ScintillaEditView` (4,986) → adapter over `ScintillaView`; `DocTabView` → `GtkNotebook`; doc model,
autosave thread, session save/restore (`session.xml` stays compatible), encoding detection (uchardet is
already portable).
**Exit:** open/edit/multi-doc/save, session restore, EOL/encoding conversions, large-file behaviour.

### P3 — Chrome and commands (3–4 weeks)
`.rc` → GTK menu generator (IDs preserved), toolbar, status bar, dock container, GTK CSS dark/light,
shortcuts (`shortcut.xml` + `ShortcutMapper` grid kept, dispatch via `GtkShortcutController`).
**Exit:** every menu item exists and dispatches to `NppBigSwitch`; user shortcuts editable and persisted.

### P4 — Dialogs (4–6 weeks)
69 templates: hand-port the 8 that carry the product (`FindReplaceDlg` 7,398, `preferenceDlg` 7,455,
`UserDefineDialog` 2,120, `ShortcutMapper`, `RunDlg`, `AboutDlg`, `WindowsDlg`, file dialogs); stub the rest.
**Exit:** find/replace incl. *Find in Files*, preferences subset, UDL editor.

### P5 — Parity features (ongoing, 2–4 months)
Macro, DocumentMap (needs minimap support — hardest), FunctionList, ProjectPanel, ClipboardHistory,
VerticalFileSwitcher, tray icon (StatusNotifierItem), plugins admin (rethought: no in-app DLL download),
shell integration (`.desktop`, MIME types, "open with").

### P6 — Plugin ABI (post-v1, 6–10 weeks + per-plugin work)

Windows `.dll` plugins cannot load in a Linux process — no PE loader, and embedding one means embedding
Wine. The plugin *sources* mostly can, and that is the real path: recompile, not adapt, and only where
the plugin touches Win32 directly.

The ABI keeps what makes N++ plugins portable: **the same numeric `NPPM_*`/`NPPN_*` constants and the same
`(msg, wParam, lParam)` call shape**, with `HWND` replaced by `npp_handle`:

```c
/* npp-plugin-abi.h — MIT, with an explicit linking exception (see legal note below) */
typedef struct { npp_handle npp; npp_handle scintilla_main; npp_handle scintilla_second; } NppData;
intptr_t npp_send_message(npp_handle h, unsigned int msg, uintptr_t w, intptr_t l);
```

Because the call shape survives, a plugin's mechanical delta is one sed pass:
`SendMessage(nppData._nppHandle, NPPM_X, ...)` → `npp_send_message(nppData.npp, NPPM_X, ...)`, plus the
header swap. A plugin that only sends messages and edits buffers ports in **hours**.

Three tiers, and you need all three to be honest about coverage:

| Tier | Shape | Covers | Cost per plugin | Runtime |
| --- | --- | --- | --- | --- |
| **T1 native `.so`** | recompiled against `npp-plugin-abi.h`, GTK3 for any panel | action plugins (text transforms, exporters, indentation, sorting) | 0.5–5 days; panels are the expensive part | GTK3 |
| **T1-hard native `.so`** | same, but the plugin owns Win32 dialogs (`CreateWindowEx`, `DialogBoxParam`, custom controls) | plugin UIs, marginal painters, `NppExec`-style consoles | 2–6 weeks: the plugin's UI must be rebuilt | GTK3 |
| **T3 legacy bridge** | Wine-hosted plugin server, out-of-process, `NPPM_*`/`SCI_*` forwarded over a local socket | Windows-only binaries with no public source | ~2 weeks of infra, then free | **Wine, opt-in, per plugin** |

Bootstrap set (the acceptance proof): `mimeTools`, `NppConverter`, `NppExport`. Measured, they are **cheap
T1-hard**, not pure T1 — each owns a few small dialogs (18 files, 1–3 `DialogBox`, 23–37 `HWND` refs), so
budget days each rather than hours. `nppPluginList` is a different animal: it is the *catalogue*, and it
is where most of the work actually lives.

**Measured demand (see `PLUGIN-AUDIT.md`)** — 26 plugins from the official catalogue, 246 entries:
7 tier-T1, 19 tier-T1-hard. The messages that dictate the ABI's *shape*, not just its numbers:
`NPPM_GETPLUGINSCONFIGDIR` (20/26 plugins), `NPPM_DMMREGASDCKDLG` (12/26),
`NPPM_MODELESSDIALOG` (11/26), `NPPM_ADDTOOLBARICON_FORDARKMODE` (11/26). Consequences:

- the ABI needs `npp_widget(npp_handle)` → `GtkWidget*` for panel hosting, because a dozen plugins bring a
  docked panel and an `HWND` cannot be handed to GTK;
- icons need a descriptor (path + scale + dark variant), not `HBITMAP`/`HICON` — 302 icons × ~7 scales are
  exchanged this way;
- implementing the **top 20 messages covers 59%** of 881 measured call sites (top 40 = 78%). Ship those,
  not 130.
- The catalogue is **three toolchains, not one**: 22 of 26 are C/C++, but `CSVLint` and `CsvQuery` are C#
  (.NET is native on Linux — a cheap separate host path) and `PreviewHTML`/`NppQrCode64` are Delphi
  (expensive, drop or rewrite).

**Plugins Admin is the real cost, not the ABI.** The shipped catalogue downloads Windows DLLs from a
Windows endpoint. A Linux catalogue needs: `.so` artifacts, per-ABI-version gating, a manifest with
ABI/GTK/arch fields, and a placement rule that survives Flatpak (install into
`$XDG_DATA_HOME/<app>/plugins`, or ship as a Flatpak extension — never into the app directory). Budget
6–10 weeks **for the ABI** and separately for this.

**Legal note:** publish the ABI header under a permissive licence with an explicit linking exception.
N++'s `PluginInterface.h` is GPLv3, which leaves the status of proprietary plugins as an argument you do
not want; a permissive header for the Linux ABI avoids it entirely while N++ itself stays GPLv3.

**Before committing to P6, the audit is already done** (`PLUGIN-AUDIT.md`): it converts "plugins someday"
into the coverage numbers above. What remains is re-running the same grep on any plugin you actually want
to ship, which takes minutes per plugin.

### P7 — Packaging, CI, tests
CMake + Ninja, GitHub Actions on Linux, Flatpak (`org.notepad--.NotepadPP`-style manifest), AppImage, deb.
Regression tests: golden files for encoding/EOL/session round-trips; screenshot diff against the Wine
build as the parity oracle.

**Total honest sizing:** usable editor with N++ feel = **P0–P4 ≈ 4–6 months solo**; respectable parity
≈ **12–18 months**; full parity incl. plugins ≈ **24+ months** plus permanent upstream-sync cost.

---

## 5. Risks (ranked by how they can kill the project)

1. **`wchar_t` is 2 bytes on Windows, 4 on Linux** — 8,435 wide tokens, but only ~150 sites are real work.
   **Decided (D6): keep `wchar_t` as UTF-32**, replace the converters and audit the `sizeof(wchar_t)` and
   `boostregex` sites. Both alternatives were rejected on measured grounds, not taste: `-fshort-wchar`
   breaks at the glibc/libstdc++/vendored-Scintilla boundary, and `char16_t` rewrites 8,435 sites to buy
   nothing this port needs. Residual risk: a 2-byte assumption hiding in code the counts cannot see
   (string widths computed from byte counts, e.g. `clipboardHistoryPanel.cpp:185-187`).
2. **Message-loop semantics.** 885 `SendMessage`, modal loops inside dialogs (`FindReplaceDlg.cpp:7111`),
   `IsDialogMessage` tab navigation, accelerator precedence, `WM_DPICHANGED`. A dispatch shim keeps this
   tractable; skipping the shim turns it into a redesign.
3. **Docking.** N++'s `DockingWnd` supports floating/tear-off containers (1,021 + 1,742 + 938 LOC).
   `GtkPaned` has none of it; `libpanel`/`libadwaita` cover panels but not tear-off tabs.
4. **Scintilla GTK4 maturity.** Mitigated by decision: GTK3 behind `platform/gtk/`, GTK4 gate in P0.
   Residual risk is GTK3's freeze (no `libadwaita` look) and a future forced migration; both are contained
   by the adapter boundary, not eliminated.
5. **Ecosystem loss.** 130 `NPPM_*` + 33 `NPPN_*` + `HWND`s means the plugin catalogue does not carry
   over. This is a product decision, not a technical one.
6. **Trademark.** GPLv3 allows the fork; the *name* "Notepad++" is Don Ho's. Ship under a different name.
7. **Upstream drift.** The port touches 167 files. Fork with a `linux` branch, keep `platform/` additive,
   and run a CI job that measures merge conflict surface on every upstream release; don't maintain a
   private copy of Scintilla — sync it as a subtree.
8. **No tests exist.** Everything you want to keep needs a test written at port time; budget for it.

---

## 6. Where reverse engineering (REA) actually helps — and where it wastes time

The full GPL source is in hand, so decompiling for *logic* is wasted effort. REA pays off in three
narrow, concrete places:

1. **Resource parity** from the shipped `notepad++.exe` (8.3 MB, available in the local Wine prefix):
   `inspect_pe_resources` gives the exact icon groups (multi-DPI), toolbar bitmaps, dialog metrics and
   menu strings — so the GTK port matches pixel intent without guessing from `.rc` alone.
2. **Plugin ABI curation**: native analysis of `mimeTools.dll`, `NppConverter.dll`, `NppExport.dll`,
   `nppPluginList.dll` answers "which of the 130 `NPPM_*` do real plugins call, with what arguments" →
   implement that set first instead of all 130 blind.
3. **Behavioural oracle**: the Wine-installed Notepad++ is the reference implementation for edge cases
   (encoding detection, EOL, session XML, marginal rendering). Runtime observation with REA captures it
   as reproducible evidence for regression tests. Wine is used as a *test oracle only* — never at runtime.

REA is a support tool here. It does not port anything.

---

## 7. Decisions

### Recorded (owner, before P0)

- **D1 Strategy — A: GTK shell over Scintilla GTK.** Rewrite `WinControls` + message pump + resources;
  reuse engine, model and data. No Wine at runtime.
- **D2 Language — C++17.** Rationale in §2 "Language".
- **D3 Toolkit — GTK3**, decided by evidence: the P0 GTK4 gate fails on drag-and-drop and its backend is a
  third-party fork two Scintilla minors behind (see §4 P0). `platform/gtk/` stays thin so GTK4 remains a
  contained future project rather than a rewrite.
- **D4 Scope of v1 — MVP:** editor + engine + tabs + session + encoding/EOL + *Find in Files* +
  highlighting + dark theme + shortcuts + UDL subset + shortcut mapper. **No plugins, no DocumentMap,
  no macro, no ProjectPanel, no tray icon, no shell integration.** Shipped as AppImage/Flatpak under its
  own name. Target: 4–6 months.
- **D5 Repository model — fork of N++ with a `linux` branch**, `platform/` kept strictly additive, and a
  CI job that reports upstream merge-conflict surface on every release.

### Upstream contribution rules constrain the PR strategy (read `AGENTS.md`)

Notepad++'s own `AGENTS.md` states: **"Support Windows only, do not add support for other platforms"**
and **"Do not modify `scintilla/` or `lexilla/`"**, plus "refactoring-only or typo-fix-only changes will be
rejected". Consequences, decided:

- The port **cannot be upstreamed as a PR**. The fork is the product; `linux` never merges into `master`.
- The two P0 portability defects are **not** PR-able to Notepad++ (both live inside `scintilla/` and
  `lexilla/`). Their correct home is **upstream Scintilla/Lexilla**, where a Linux build fix is on-topic;
  Notepad++ then inherits it whenever it syncs those subtrees. Fix them locally in P1, and offer them
  upstream separately.
- PRs to Notepad++ stay limited to Windows-side changes we genuinely need — otherwise the fork diverges
  for no reason and every upstream sync gets more expensive.

### Still open at P0

- **D6 `wchar_t` policy — DECIDED: keep `wchar_t`/`std::wstring` and treat it as UTF-32 on Linux.**
  Not `char16_t`, not `-fshort-wchar`. The measurement decides it:

  | Policy | Measured cost | Verdict |
  | --- | --- | --- |
  | A `-fshort-wchar` | breaks **81 glibc `wcs*` sites** (glibc's `wchar_t` is 4 bytes), libstdc++'s `std::wstring` instantiations and `std::locale` facets, and makes vendored **Scintilla internally inconsistent** (`UniConversion.cxx:275` branches on `sizeof(wchar_t)==2` while `Document.cxx:3215-3223` branches on `#ifdef _WIN32`) → astral characters truncated in code `AGENTS.md` forbids editing | rejected |
  | B `char16_t`/`std::u16string` | **8,435 token sites** (4,594 wide literals + 2,064 `wstring` + 1,612 `wchar_t` + 165 `L'`), 1,578 declarations, new `char16_t` converters where pugixml has none (`NppXml.h:180,214`), plus a change of shape in the plugin ABI | rejected |
  | **C `wchar_t` as UTF-32** | **~8 conversion functions** (all 261 call sites funnel through `Common.cpp:398,478,525,556,607,621`), **37 `sizeof(wchar_t)` sites**, the **98 MSVC-only sites** (`wcscpy_s`, `_wcsicmp`, `_snwprintf`, `_wtoi`) that must be rewritten under *any* policy, and **2 boostregex files** | **chosen** |

  Why C is cheap: the 4,594 `L"…"` literals need **no change** (GCC emits them as 4-byte wide), the 81
  glibc `wcs*` calls **work natively**, `pugixml`'s `wchar_selector<4>` (`pugixml.cpp:1877-1896`) already
  handles the case, and the Scintilla edge is already UTF-8 (`Buffer.cpp:1364`, keyword lists at
  `ScintillaEditView.cpp:3621`").

  Migration list this creates (P1/P2): replace the Win32 converters in `MISC/Common/Common.cpp` with
  portable UTF-8↔UTF-32; audit the 37 `sizeof(wchar_t)` sites (they are buffer arithmetic and survive, but
  `Common.cpp:2476` compares against `UINT16_MAX/sizeof(WCHAR)` and assumes 2 bytes); rewrite the 98
  MSVC-only string functions; and audit `boostregex/UTF8DocumentIterator.h:88` (`wchar_t m_character[2]`
  surrogate pairs) — the one place that is UTF-16 by construction.
- **D7 Dock container** — custom container vs `libpanel`/`libadwaita` (tear-off tabs need custom code
  either way).
- **D8 Plugin policy for post-v1** — native `npp-linux` ABI + curated compat vs no plugins at all.
  An out-of-process Wine host defeats the purpose; keep it only as a data-migration aid.
  Mechanics and tiers in §4 P6. **Not blocking:** what *is* blocking is the P1 hook — `npp_handle` and
  message-shaped dispatch must exist from P1, because retrofitting them costs a second pass over the
  whole message surface.

---

## 8. Immediate next actions

1. `git init` here (`.gitignore` already excludes the 66 MB `upstream/` clone), commit this plan, then
   add the fork remote and create the `linux` branch.
2. Run **P0** as a throwaway spike in `spike/p0/`: CMake + `scintilla/gtk` + `lexilla` + a GTK window.
   Timebox: 10 working days. No production code until the spike answers D2.
3. While P0 runs, port `menuCmdID.h` + `Notepad_plus.rc` → GTK menu generator (read-only design, no risk).
4. Then start P1 with `platform/` and a hard-failing `npp_compat.h`, and track the compile-error burn-down.
