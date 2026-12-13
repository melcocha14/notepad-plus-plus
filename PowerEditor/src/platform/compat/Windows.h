// Windows.h — build seam for the Notepad++ Linux port.
//
// This one-line shim exists so that "-I PowerEditor/src/platform/compat" makes every
// #include <Windows.h> in the Notepad++ tree resolve to the compatibility seam instead of
// the Windows SDK. It therefore pulls in ../npp_compat.h, which turns every Win32 call
// into a loud, greppable compile error with the "npp-port:" prefix.
//
// See ../npp_compat.h for what the seam does and does not do, and
// port/tools/win32-burndown.sh for the measurement that consumes it.
#include "../npp_compat.h"
