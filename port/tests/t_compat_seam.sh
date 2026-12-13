#!/usr/bin/env bash
#
# t_compat_seam.sh -- prove that the Win32 compatibility seam works.
#
# The seam (PowerEditor/src/platform/npp_compat.h) replaces <windows.h> on
# Linux and turns every Win32 call into a compile error whose message starts
# with the fixed prefix "npp-port:".  This script proves that property with
# four cases:
#
#   1. a translation unit that CALLS a Win32 function must fail to compile,
#      and the compiler output must contain "npp-port: <function>";
#   2. a translation unit that includes the seam and uses only portable code
#      must compile with exit code 0;
#   3. a translation unit that includes <windows.h> -- with the shim directory
#      on the include path -- must resolve to the seam (it can then use HWND,
#      which only the seam provides);
#   4. the script itself exits non-zero if any expectation fails;
#   5. the Clang branch of the declaration macros expands to a complete
#      declaration.
#
# Every case prints PASS or FAIL, and the exit code is 0 only if all of them
# passed.
#
# The scratch files live in a fresh temporary directory outside the repository
# and are removed when the script ends.

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PLATFORM_DIR="$ROOT/PowerEditor/src/platform"
COMPAT_DIR="$PLATFORM_DIR/compat"
CXX="${CXX:-g++}"
STD="-std=c++17"

# The scratch directory: created with mktemp outside the repository, and
# verified to be outside it (a hostile TMPDIR must not put scratch into the
# tree that is being measured).
WORK="$(mktemp -d)"
case "$WORK" in
    "$ROOT"/*) WORK="$(mktemp -d /tmp/npp-compat-seam-XXXXXX)" ;;
esac
cleanup() { rm -rf "$WORK"; }
trap cleanup EXIT

failures=0

pass() {
    echo "PASS  $1"
}

fail() {
    echo "FAIL  $1"
    if [ -n "${2:-}" ]; then
        echo "      $2"
    fi
    failures=$((failures + 1))
}

# ---------------------------------------------------------------------------
# Case 1: a Win32 call must fail to compile, with our message.
# ---------------------------------------------------------------------------

cat > "$WORK/call.cpp" <<'EOF'
#include <windows.h>

int main()
{
    // The style argument is 0 and not WS_CHILD on purpose: the seam does not
    // define the WS_* constants (that is a documented omission), and an
    // undeclared constant would stop the compiler before it reaches the call.
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"npp", 0, 0, 0, 10, 10,
                                nullptr, nullptr, nullptr, nullptr);
    return hwnd == nullptr ? 0 : 1;
}
EOF

"$CXX" $STD -fsyntax-only -I"$COMPAT_DIR" "$WORK/call.cpp" > "$WORK/call.log" 2>&1
call_status=$?

if [ "$call_status" -eq 0 ]; then
    fail "case 1: calling CreateWindowExW must not compile" \
         "the compiler exited with 0, so the call was accepted"
elif grep -q 'npp-port: CreateWindowExW' "$WORK/call.log"; then
    pass "case 1: calling CreateWindowExW fails to compile with 'npp-port: CreateWindowExW' (exit $call_status)"
else
    fail "case 1: calling CreateWindowExW must not compile" \
         "it did not compile, but the output has no 'npp-port: CreateWindowExW' line"
    sed -n '1,5p' "$WORK/call.log" | sed 's/^/      | /'
fi

# The same call, spelled with the plain (non-"W") name, must fail as well:
# the seam covers the whole API, not one spelling of it.
cat > "$WORK/call_ansi.cpp" <<'EOF'
#include <windows.h>

int main()
{
    HWND hwnd = CreateWindowEx(0, L"STATIC", L"npp", 0, 0, 0, 10, 10,
                               nullptr, nullptr, nullptr, nullptr);
    return hwnd == nullptr ? 0 : 1;
}
EOF

"$CXX" $STD -fsyntax-only -I"$COMPAT_DIR" "$WORK/call_ansi.cpp" > "$WORK/call_ansi.log" 2>&1
call_ansi_status=$?

if [ "$call_ansi_status" -ne 0 ] && grep -q 'npp-port: CreateWindowEx' "$WORK/call_ansi.log"; then
    pass "case 1b: calling CreateWindowEx (ANSI spelling) fails too (exit $call_ansi_status)"
else
    fail "case 1b: calling CreateWindowEx (ANSI spelling) must fail as well" \
         "exit $call_ansi_status"
fi

# ---------------------------------------------------------------------------
# Case 1c: the seam deliberately does NOT define the WM_* / WS_* style
# constants.  Those surface as undeclared identifiers, which is a coupling
# signal of its own.
# ---------------------------------------------------------------------------

cat > "$WORK/constant.cpp" <<'EOF'
#include <windows.h>

int main()
{
    return WM_USER;
}
EOF

"$CXX" $STD -fsyntax-only -I"$COMPAT_DIR" "$WORK/constant.cpp" > "$WORK/constant.log" 2>&1
constant_status=$?

if [ "$constant_status" -ne 0 ] && grep -q "WM_USER" "$WORK/constant.log"; then
    pass "case 1c: an undeclared WM_* constant is reported as an undeclared identifier (exit $constant_status)"
else
    fail "case 1c: an undeclared WM_* constant must be reported" \
         "exit $constant_status"
fi

# ---------------------------------------------------------------------------
# Case 2: the seam alone must not break a portable translation unit.
# ---------------------------------------------------------------------------

cat > "$WORK/portable.cpp" <<'EOF'
#include <windows.h>

#include <string>
#include <vector>

int main()
{
    std::vector<std::string> names;
    names.push_back("npp");

    RECT rect = {0, 0, 10, 10};
    COLORREF colour = RGB(1, 2, 3);
    LONG_PTR value = MAKELONG(1, 2);
    int x = GET_X_LPARAM(value);

    return (int)names.size() + rect.right + (int)colour + x;
}
EOF

"$CXX" $STD -fsyntax-only -I"$COMPAT_DIR" "$WORK/portable.cpp" > "$WORK/portable.log" 2>&1
portable_status=$?

if [ "$portable_status" -eq 0 ]; then
    pass "case 2: a portable translation unit that includes the seam compiles (exit 0)"
else
    fail "case 2: a portable translation unit that includes the seam must compile" \
         "exit $portable_status"
    sed -n '1,5p' "$WORK/portable.log" | sed 's/^/      | /'
fi

# ---------------------------------------------------------------------------
# Case 3: the shim must make <windows.h> resolve to the seam.
#
# The proof is that HWND -- a type that only the seam defines -- is usable
# after a plain #include <windows.h>, and that the compile succeeds.
# ---------------------------------------------------------------------------

cat > "$WORK/shim.cpp" <<'EOF'
#include <windows.h>

// HWND is defined by the seam only: if <windows.h> had resolved to a real
// Windows SDK header, this would not compile on Linux either -- but the
// point of the case is that the include resolved to the seam at all.
static HWND the_window = nullptr;

int main()
{
    return the_window == nullptr ? 0 : 1;
}
EOF

"$CXX" $STD -fsyntax-only -I"$COMPAT_DIR" "$WORK/shim.cpp" > "$WORK/shim.log" 2>&1
shim_status=$?

if [ "$shim_status" -eq 0 ]; then
    pass "case 3: #include <windows.h> resolves to the seam and HWND is usable (exit 0)"
else
    fail "case 3: #include <windows.h> must resolve to the seam" \
         "exit $shim_status"
    sed -n '1,5p' "$WORK/shim.log" | sed 's/^/      | /'
fi

# The same include without the shim directory on the include path must NOT
# resolve: that proves the shim is what makes it work, and not some system
# header that happens to be installed.
cat > "$WORK/noshim.cpp" <<'EOF'
#include <windows.h>
int main() { return 0; }
EOF

"$CXX" $STD -fsyntax-only "$WORK/noshim.cpp" > "$WORK/noshim.log" 2>&1
noshim_status=$?

if [ "$noshim_status" -ne 0 ] && grep -q 'fatal error:' "$WORK/noshim.log" && grep -q 'windows\.h' "$WORK/noshim.log"; then
    pass "case 3b: without the shim on the include path, <windows.h> does not resolve (exit $noshim_status)"
else
    fail "case 3b: without the shim, <windows.h> must not resolve" \
         "exit $noshim_status"
fi

# ---------------------------------------------------------------------------
# Case 4: the seam must be safe to include twice.
# ---------------------------------------------------------------------------

cat > "$WORK/twice.cpp" <<EOF
#include <windows.h>
#include <windows.h>
#include "$PLATFORM_DIR/npp_compat.h"

int main()
{
    return 0;
}
EOF

"$CXX" $STD -fsyntax-only -I"$COMPAT_DIR" "$WORK/twice.cpp" > "$WORK/twice.log" 2>&1
twice_status=$?

if [ "$twice_status" -eq 0 ]; then
    pass "case 4: the seam is safe to include twice (exit 0)"
else
    fail "case 4: the seam must be safe to include twice" \
         "exit $twice_status"
    sed -n '1,5p' "$WORK/twice.log" | sed 's/^/      | /'
fi

# ---------------------------------------------------------------------------
# Case 5: the Clang branch of the declaration macros must expand to a
# complete declaration (its text is compiled here: Clang is not installed).
# ---------------------------------------------------------------------------

branch="$(sed -n '/^#if NPP_PORT_HAS_ERROR_ATTRIBUTE/,/^#else/p' "$PLATFORM_DIR/npp_compat.h")"
{
    printf '%s\n' "$branch" | sed -n '/^#  define NPP_PORT_DECL/,/^$/p'
    echo 'NPP_PORT_DECL(int, NppPortProbe, (void))'
    echo 'NPP_PORT_DECL_VOID(NppPortProbeVoid, (void))'
} > "$WORK/clang_branch.cpp"
"$CXX" $STD -fsyntax-only -w "$WORK/clang_branch.cpp" > "$WORK/clang_branch.log" 2>&1
clang_branch_status=$?
if [ "$clang_branch_status" -eq 0 ]; then
    pass "case 5: the Clang branch of NPP_PORT_DECL expands to a complete declaration (exit 0)"
else
    fail "case 5: the Clang branch of NPP_PORT_DECL must expand to a complete declaration" \
         "exit $clang_branch_status"
fi

# ---------------------------------------------------------------------------

echo
if [ "$failures" -eq 0 ]; then
    echo "0 failure(s)"
    exit 0
fi

echo "$failures failure(s)"
exit 1
