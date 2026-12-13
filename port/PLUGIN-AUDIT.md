# Plugin portability audit (measured)

Sample: 26 plugins resolved from the **official catalogue (246 entries, `pl.x64.json`)** and shallow-cloned,
plus the 3 plugins shipped with Notepad++ (`mimeTools`, `NppConverter`, `NppExport`).
Method: per-repo grep of source for `NPPM_*` uses (definitions excluded), `SendMessage`, `CreateWindowEx`,
`DialogBox*`, `HWND`, `HBITMAP/HICON/LoadImage`, `Reg*`, GDI. Repos under `/tmp/npplint/src`.
Read-only; nothing in the plan or the candidate changed.

## Result by tier

| Tier | Count | Plugins | Per-plugin delta for a Linux port |
| --- | --- | --- | --- |
| **T1** — messages + buffer edits only, no own window | **7** | `XMLTools`, `NppExport`, `SpeechPlugin`, + 4 non-C++ (below) | header swap + `sed` of `SendMessage(` → `npp_send_message(`; hours to days |
| **T1-hard** — owns Win32 dialogs/windows | **19** | `PythonScript`, `NppExec`, `ComparePlus`, `Explorer`, `DSpellCheck`, `NppSnippets`, `HTMLTag`, `NppFTP`, `NPPJSONViewer`, `NppConverter`, `NppTaskList`, `nppcrypt`, `NppTextViz`, `QuickText`, `NppSaveAsAdmin`, `ColumnTools`, `BetterMultiSelection`, `SurroundSelection`, **`mimeTools`** | the plugin's UI must be rebuilt in GTK: 2–6 weeks each |
| **T3** — no public source (SourceForge binaries) or unresolved | rest of the 246 | — | only an out-of-process Wine bridge, or drop |

**Correcting my earlier claim:** the three plugins Notepad++ ships are **not** pure T1. `mimeTools`
(18 files, 1 `DialogBox`, 23 `HWND`) and `NppConverter` (18 files, 3 dialogs, 37 `HWND`) own small dialogs.
They are cheap T1-hard — days, not weeks — but they are not a no-op.

## The finding that changes the plan: the catalogue is not one toolchain

| Toolchain | Plugins found | What it means on Linux |
| --- | --- | --- |
| C/C++ (Win32) | 22 of 26 | the assumed case: recompile, port the UI |
| **C# / .NET** | `CSVLint` (60 files, 110 `NPPM_` uses), `CsvQuery` (158 files, 94) | .NET **is native on Linux**. These port *easier* than the C++ ones — no Win32 UI, only the message API. A separate but cheap host path. |
| **Pascal / Delphi** | `PreviewHTML` (14 files), `NppQrCode64` (3) | VCL-bound: FPC/LCL rebuild, or rewrite. Expensive, low value. |

"Recompile the sources" is therefore not one job. Budget three toolchains or explicitly drop two.

## What the ABI must actually provide (demand, not speculation)

| Message | Plugins using it | Consequence for the ABI |
| --- | --- | --- |
| `NPPM_GETPLUGINSCONFIGDIR` | **20 / 26** | config dir semantics (XDG) must exist in the ABI from v1 — nearly every plugin stores state |
| `NPPM_DMMREGASDCKDLG` | **12 / 26** | the ABI must hand a plugin a **host widget** for a docked panel, not an `HWND` |
| `NPPM_MODELESSDIALOG` | 11 / 26 | modeless dialog registration needs a GTK container, not message forwarding |
| `NPPM_ADDTOOLBARICON_FORDARKMODE` | 11 / 26 | icons are first-class: the ABI needs an icon descriptor (path + scale + dark variant), not `HBITMAP`/`HICON` |
| `NPPM_GETCURRENTSCINTILLA` | 21 / 26 | handle-based Scintilla access is exactly right; keep it |
| `NPPM_CREATESCINTILLAHANDLE` | 3 / 26 | can stay, as a handle factory |

**Verdict on the proposed ABI:** it holds, with two additions —
`npp_widget(npp_handle)` returning a `GtkWidget*` for panel hosting, and an icon descriptor struct
replacing `HBITMAP`/`HICON`. Everything else in `npp_handle` + `npp_send_message` covers the measured demand.

## Curated implementation order (the cheap win)

881 `NPPM_*` call sites across the sample:

| Implement | Covers |
| --- | --- |
| top 10 messages | **41%** |
| top 20 messages | **59%** |
| top 30 messages | **70%** |
| top 40 messages | **78%** |
| all ~130 | 100%, at roughly 3× the effort of the top 40 |

Implement the top 20, ship with 3–5 real plugins as proof, and stop. The long tail is not worth
linear cost.

Note: `PythonScript` (1,186 files) wraps ~98 messages of the API generically to expose them to Python;
it is cheap *per message* but needs the widest surface. It is the single plugin that justifies going past
the top 40 — and only if you want the Python plugin ecosystem.

## Revised effort for P6

| Item | Estimate |
| --- | --- |
| ABI header + handle registry + message dispatch | 3–4 weeks |
| Panel/dialog widget hosting (`npp_widget`, dock integration with the port's dock container) | 3–4 weeks |
| Toolbar icon descriptor + dark variants (302 icons × ~7 scales) | 1–2 weeks |
| Port the 3 shipped plugins | 2–4 weeks |
| Curated NPPM set (top 20 + the panel messages) | runs alongside |
| C# host path (optional, unlocks CSVLint/CsvQuery) | 2–3 weeks |
| Linux plugin catalogue (manifest, ABI gating, Flatpak placement) | 4–6 weeks |
| **Realistic v1.1 ceiling** | **top-20 API + panels + the 3 shipped plugins + a catalogue of T1 finds**; not "the whole 246" |

## Not resolved in this sample

10 of 33 targeted plugins never resolved to a public GitHub source (SourceForge-only or renamed):
`MarkdownViewer++`, `NppMenuSearch`, `NppCalc`, `OpenFileInSolution`, `LocationNav`, `EmmetNPP`,
`SQLinForm`, `AutoCodepage`, `NppConsole`, `AnalysePlugin`. Treat them as T3 until a source is found:
their absence inflates every "no public source" number in any coverage claim.
