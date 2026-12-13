// sdkddkver.h — build seam for the Notepad++ Linux port.
//
// The Notepad++ tree includes #include <sdkddkver.h>, which does not exist on Linux. This one-line
// shim maps it onto the compatibility seam in ../npp_compat.h, so that the translation
// unit keeps parsing and the Win32 calls it makes become loud, greppable compile
// errors with the "npp-port:" prefix instead of a "No such file or directory" that
// would hide them.
//
// See ../npp_compat.h for what the seam does and does not do, and
// port/tools/win32-burndown.sh for the measurement that consumes it.
#include "../npp_compat.h"
