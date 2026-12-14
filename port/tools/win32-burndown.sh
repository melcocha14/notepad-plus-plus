#!/usr/bin/env bash
#
# win32-burndown.sh -- measure how much Win32 coupling Notepad++ still has.
#
# The idea
# --------
# The Linux port of Notepad++ needs a burn-down metric: how many Win32 calls
# are still in the tree, and where.  The measurement is deliberately crude and
# deliberately loud:
#
#   * every translation unit of PowerEditor/src is compiled with
#     "g++ -fsyntax-only -std=c++20 -fmax-errors=400"; the standard matches the
#     product build (notepadPlus.Cpp.props: <LanguageStandard>stdcpp20), because
#     measuring at an older standard reports failures the product does not have;
#   * the include path carries PowerEditor/src/platform/compat, so that every
#     "#include <windows.h>" in the tree resolves to the compatibility seam
#     (PowerEditor/src/platform/npp_compat.h);
#   * the seam turns every Win32 call into a compile error whose message
#     starts with the fixed prefix "npp-port:".
#
# The output is a TSV with one row per translation unit:
#
#     file <TAB> total_errors <TAB> npp_port_errors <TAB> first_error
#
# and a summary with the per-module totals.
#
# Honesty about the noise
# -----------------------
# "total_errors" counts the " error: " lines of the compiler, "npp_port_errors"
# counts the lines that carry the "npp-port:" prefix.  The second number is a
# LOWER BOUND: a file that dies early on an undeclared WM_* constant, on a
# missing type or on a C++20-only construct never reaches the calls, and
# therefore reports fewer "npp-port:" hits than it really has Win32 coupling.
# Both numbers are printed side by side for exactly that reason, and files
# that failed for a reason that has nothing to do with Win32 (a missing
# header, a missing include directory, a C++ standard mismatch) are reported
# in their own class instead of being folded into the coupling numbers.
#
# Usage
# -----
#     bash port/tools/win32-burndown.sh [options]
#
#         --tsv <path>   write the TSV to <path> (default: a file in $TMPDIR)
#         --quiet        do not print the per-file table, only the summary
#         --help         print this text
#
# Nothing outside the repository is modified, and no file of the repository is
# modified either: the tool only reads the tree and writes its report.

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SRC_DIR="$ROOT/PowerEditor/src"
COMPAT_DIR="$ROOT/PowerEditor/src/platform/compat"
PROPS="$ROOT/PowerEditor/visual.net/notepadPlus.Cpp.props"
VCPROJ="$ROOT/PowerEditor/visual.net/notepadPlus.vcxproj"

# The MSVC project lists the translation units that the Windows build really
# compiles.  Comparing that list with the files measured here says whether the
# measurement covers the same ground as the product build.
PROJECT_FILES=""
if [ -f "$VCPROJ" ]; then
    PROJECT_FILES="$(grep -o '<ClCompile Include="[^"]*"' "$VCPROJ" | sed 's/.*Include="//; s/"$//')"
fi

CXX="${CXX:-g++}"
STD="-std=c++20"
MAX_ERRORS="-fmax-errors=400"
TMP_BASE="${TMPDIR:-/tmp}"

# A compiler that does not work must stop the tool before the measurement.
if ! COMPILER_VERSION="$("$CXX" --version 2>&1)"; then
    echo "win32-burndown.sh: the compiler '$CXX' does not work ('$CXX --version' failed)." >&2
    exit 1
fi
COMPILER_VERSION_LINE="$(printf '%s\n' "$COMPILER_VERSION" | head -n 1)"

TSV_PATH=""
QUIET=0

while [ $# -gt 0 ]; do
    case "$1" in
        --tsv)   TSV_PATH="$2"; shift 2 ;;
        --quiet) QUIET=1; shift ;;
        --help)  sed -n '2,45p' "$0"; exit 0 ;;
        *)       echo "win32-burndown.sh: unknown option '$1'" >&2; exit 2 ;;
    esac
done

if [ -z "$TSV_PATH" ]; then
    TSV_PATH="$(mktemp "$TMP_BASE/npp-win32-burndown-XXXXXX.tsv")"
fi

# The TSV destination must be usable before the measurement starts. An existing
# writable file is fine even when its directory is not writable, because the report
# is copied over it rather than created in the directory (cp only needs the file).
TSV_DIR="$(dirname "$TSV_PATH")"
if [ -e "$TSV_PATH" ]; then
    if [ ! -f "$TSV_PATH" ] || [ ! -w "$TSV_PATH" ]; then
        echo "win32-burndown.sh: the TSV destination '$TSV_PATH' exists but is not a writable file." >&2
        exit 1
    fi
elif [ ! -d "$TSV_DIR" ] || [ ! -w "$TSV_DIR" ]; then
    echo "win32-burndown.sh: the TSV destination '$TSV_PATH' cannot be created (directory '$TSV_DIR' is missing or not writable)." >&2
    exit 1
fi
if ! TSV_WORK="$(mktemp "$TMP_BASE/npp-win32-tsv-XXXXXX")"; then
    echo "win32-burndown.sh: could not create the TSV scratch file in '$TMP_BASE'." >&2
    exit 1
fi

# ---------------------------------------------------------------------------
# The include directories and the preprocessor definitions are the ones the
# Windows build uses: they are read out of notepadPlus.Cpp.props (the
# AdditionalIncludeDirectories and ExternalIncludePath entries) and of
# notepadPlus.vcxproj.  Nothing is hard-coded here.
# ---------------------------------------------------------------------------

INCLUDE_FLAGS=()
DEFINE_FLAGS=()
MISSING_INCLUDE_DIRS=()

read_include_dirs() {
    # The props file stores them as one semicolon-separated list.
    local raw
    raw="$(grep -o '<AdditionalIncludeDirectories>[^<]*' "$PROPS" | head -n 1 | sed 's/^[^>]*>//')"
    raw="$raw;$(grep -o '<ExternalIncludePath>[^<]*' "$PROPS" | head -n 1 | sed 's/^[^>]*>//')"

    local dir
    local abs
    local IFS=';'
    for dir in $raw; do
        # Skip the MSBuild placeholders such as "$(AdditionalIncludeDirectories)".
        case "$dir" in
            # Skip the MSBuild placeholders, which are spelled
            # "$(AdditionalIncludeDirectories)" or "%(PreprocessorDefinitions)".
            *'('*|"") continue ;;
        esac
        dir="$(printf '%s' "$dir" | tr '\\' '/')"
        # The paths are relative to the directory of the props file.
        abs="$(cd "$ROOT/PowerEditor/visual.net/$(dirname "$dir")" 2>/dev/null && pwd)/$(basename "$dir")"
        if [ -d "$abs" ]; then
            INCLUDE_FLAGS+=("-I$abs")
        else
            MISSING_INCLUDE_DIRS+=("$dir")
        fi
    done
}

read_define_flags() {
    local raw
    raw="$(grep -o '<PreprocessorDefinitions>[^<]*' "$PROPS" | head -n 1 | sed 's/^[^>]*>//')"

    local def
    local IFS=';'
    for def in $raw; do
        case "$def" in
            *'('*|"") continue ;;
        esac
        # The Windows build names the Windows 7 version numbers symbolically;
        # the numeric values are substituted here, because a macro whose value
        # is an undefined identifier is not a macro at all.
        case "$def" in
            _WIN32_WINNT=*)  def="_WIN32_WINNT=0x0601" ;;
            NTDDI_VERSION=*) def="NTDDI_VERSION=0x06010000" ;;
        esac
        DEFINE_FLAGS+=("-D$def")
    done
}

read_include_dirs
read_define_flags

# The seam itself: this is what makes every "#include <windows.h>" in the tree
# resolve to PowerEditor/src/platform/compat/windows.h.
INCLUDE_FLAGS+=("-I$COMPAT_DIR")
# The vendored Boost regex headers are needed by the sources that use them.
if [ -d "$ROOT/boostregex" ]; then
    INCLUDE_FLAGS+=("-I$ROOT/boostregex")
fi

# ---------------------------------------------------------------------------
# Compile every translation unit and count.
# ---------------------------------------------------------------------------

LOG_DIR="$(mktemp -d "$TMP_BASE/npp-win32-logs-XXXXXX")"

total_files=0
files_clean=0
files_with_marker=0
total_npp_port=0
total_errors=0
fatal_files=0
cxx_standard_files=0
other_files=0
no_diag_files=0
files_in_project=0
files_not_in_project=0
capped_files=0

# The per-module accumulators.
declare -A MOD_FILES
declare -A MOD_MARKER
declare -A MOD_NPP
declare -A MOD_ERRORS

module_of() {
    # $1 = path relative to PowerEditor/src
    local rel="$1"
    case "$rel" in
        WinControls/*)        echo "WinControls" ;;
        ScintillaComponent/*) echo "ScintillaComponent" ;;
        MISC/*)               echo "MISC" ;;
        DarkMode/*)           echo "DarkMode" ;;
        */*)                  echo "other (vendored)" ;;
        *)                    echo "root" ;;
    esac
}

in_msvc_project() {
    # $1 = path relative to PowerEditor/src
    local win_path
    win_path="..\\src\\$(printf '%s' "$1" | tr '/' '\\')"
    printf '%s\n' "$PROJECT_FILES" | grep -q -F -- "$win_path"
}

printf 'file\ttotal_errors\tnpp_port_errors\tfirst_error\n' > "$TSV_WORK"

while IFS= read -r file; do
    rel="${file#"$SRC_DIR"/}"
    module="$(module_of "$rel")"
    total_files=$((total_files + 1))

    log="$LOG_DIR/$(printf '%s' "$rel" | tr '/' '_').log"
    "$CXX" $STD $MAX_ERRORS "${DEFINE_FLAGS[@]}" "${INCLUDE_FLAGS[@]}" -fsyntax-only "$file" > "$log" 2>&1
    status=$?

    err_count="$(grep -c ' error: ' "$log")"
    npp_count="$(grep -c 'npp-port:' "$log")"
    first_error="$(grep -m 1 ' error: ' "$log" | sed 's/.* error: //' | tr '\t' ' ' | cut -c1-160)"

    total_errors=$((total_errors + err_count))
    total_npp_port=$((total_npp_port + npp_count))

    MOD_FILES["$module"]=$(( ${MOD_FILES["$module"]:-0} + 1 ))
    MOD_ERRORS["$module"]=$(( ${MOD_ERRORS["$module"]:-0} + err_count ))
    MOD_NPP["$module"]=$(( ${MOD_NPP["$module"]:-0} + npp_count ))

    if in_msvc_project "$rel"; then
        files_in_project=$((files_in_project + 1))
    else
        files_not_in_project=$((files_not_in_project + 1))
    fi

    # Clean means "the compiler really succeeded", not "no error line".
    if [ "$status" -eq 0 ] && [ "$err_count" -eq 0 ]; then
        files_clean=$((files_clean + 1))
    fi

    if [ "$npp_count" -gt 0 ]; then
        files_with_marker=$((files_with_marker + 1))
        MOD_MARKER["$module"]=$(( ${MOD_MARKER["$module"]:-0} + 1 ))
    fi

    # The classification of the failure, when there is one.
    if [ "$status" -ne 0 ]; then
        # A file that hit the error cap is under-reported: the compiler stopped
        # before it reached the rest of the file.
        if [ "$err_count" -ge 400 ]; then
            capped_files=$((capped_files + 1))
        fi
        if [ "$err_count" -eq 0 ]; then
            # Failed without a diagnostic: its own class, never clean.
            no_diag_files=$((no_diag_files + 1))
        elif grep -q 'fatal error:' "$log"; then
            fatal_files=$((fatal_files + 1))
        elif grep ' error: ' "$log" | grep -qE "std::span|std::ranges|requires C\+\+20|only available with .C\+\+20"; then
            cxx_standard_files=$((cxx_standard_files + 1))
        else
            other_files=$((other_files + 1))
        fi
    fi

    printf '%s\t%s\t%s\t%s\n' "$rel" "$err_count" "$npp_count" "$first_error" >> "$TSV_WORK"
done < <(find "$SRC_DIR" -name '*.cpp' | sort)

# A unit that exited non-zero without a diagnostic was not really compiled:
# the measurement cannot be attributed to real compilations.
if [ "$no_diag_files" -gt 0 ]; then
    echo "win32-burndown.sh: $no_diag_files translation unit(s) exited non-zero without any compiler diagnostic." >&2
    exit 1
fi

# The report counts only when the TSV really reached its destination.
if ! cp "$TSV_WORK" "$TSV_PATH" 2>/dev/null || [ ! -s "$TSV_PATH" ]; then
    echo "win32-burndown.sh: the TSV could not be written to '$TSV_PATH'." >&2
    exit 1
fi

# ---------------------------------------------------------------------------
# Report.
# ---------------------------------------------------------------------------

echo "Notepad++ Win32 burn-down -- measurement of the remaining Windows coupling"
echo
echo "compiler          : $COMPILER_VERSION_LINE"
echo "flags             : $STD $MAX_ERRORS -fsyntax-only"
echo "seam              : $COMPAT_DIR (every <windows.h> resolves to the seam)"
echo "include dirs      : ${#INCLUDE_FLAGS[@]} (derived from notepadPlus.Cpp.props)"
echo "translation units : $total_files"
echo "  of those, in the MSVC project : $files_in_project"
echo "  of those, not in the MSVC project : $files_not_in_project"
echo
echo "SUMMARY"
echo "  files compiled without a single error    : $files_clean / $total_files"
echo "  files with at least one npp-port marker : $files_with_marker / $total_files"
echo "  total npp-port: markers                   : $total_npp_port"
echo "  total error: lines                       : $total_errors"
echo
echo "PER MODULE"
printf '  %-22s %8s %10s %10s %10s\n' "module" "files" "w/marker" "npp-port:" "errors"
for module in WinControls ScintillaComponent MISC DarkMode "other (vendored)" root; do
    if [ -n "${MOD_FILES[$module]:-}" ]; then
        printf '  %-22s %8s %10s %10s %10s\n' "$module" \
            "${MOD_FILES[$module]}" "${MOD_MARKER[$module]:-0}" \
            "${MOD_NPP[$module]}" "${MOD_ERRORS[$module]}"
    fi
done
echo
echo "FAILURES THAT ARE NOT Win32 COUPLING (reported separately, not folded"
echo "into the coupling numbers above)"
echo "  files that stopped in the preprocessor (fatal error:) : $fatal_files"
echo "  files that need a newer C++ standard than -std=c++20   : $cxx_standard_files"
echo "  files that failed for other reasons                   : $other_files"
echo "  files that failed without any compiler diagnostic      : $no_diag_files"
echo "  files that hit the -fmax-errors=400 cap (under-reported): $capped_files"
if [ "${#MISSING_INCLUDE_DIRS[@]}" -gt 0 ]; then
    echo "  include directories of the Windows build that do not exist in this tree:"
    for dir in "${MISSING_INCLUDE_DIRS[@]}"; do
        echo "    - $dir"
    done
fi
echo
echo "NOISE WARNING"
echo "  A file that dies on a missing type or on a missing constant (an"
echo "  undeclared WM_*, for instance) never reaches the Win32 calls, so it"
echo "  reports FEWER 'npp-port:' hits than it really has coupling.  The"
echo "  npp_port_errors column is a lower bound; the total_errors column is"
echo "  what the file costs on Linux as it stands."
echo
echo "MOST FREQUENT UNDECLARED IDENTIFIERS"
echo "  (the Windows constants the seam deliberately does not define; these"
echo "  are the coupling that the npp-port: counter does NOT see)"
grep -hoE "‘[^’]+’ (was not declared in this scope|has not been declared)" "$LOG_DIR"/*.log 2>/dev/null \
    | sed -E "s/‘//; s/’.*//" | sort | uniq -c | sort -rn | head -n 15 \
    | while read -r count name; do printf '  %6s  %s\n' "$count" "$name"; done
echo
echo "TSV written to: $TSV_PATH"

if [ "$QUIET" -eq 0 ]; then
    echo
    echo "20 WORST FILES BY TOTAL ERRORS"
    printf '  %6s %6s  %s\n' "errors" "npp" "file"
    tail -n +2 "$TSV_PATH" | sort -t"$(printf '\t')" -k2,2nr | head -n 20 | \
    while IFS=$'\t' read -r file errs npp _first; do
        printf '  %6s %6s  %s\n' "$errs" "$npp" "$file"
    done
fi
