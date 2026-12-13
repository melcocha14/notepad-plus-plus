// Build-time compatibility shim for the Lexilla tree that is built inside /tmp/gtk4-gate.
//
// lexilla/lexers/LexUser.cxx (Notepad++'s "user" lexer) includes <windows.h> although it
// uses no Win32 API at all. On MSVC, <windows.h> drags in <string.h> and <stdlib.h>; the file
// relies on that for strlen()/strcmp() and on the MSVC-only _itoa().
//
// This header is NOT part of any third-party tree: it lives in the gate directory and is put
// on the include path of the Lexilla build only (see the Makefile). It keeps the Lexilla
// sources compilable on Linux without modifying a single third-party file.
//
// The same trick is already used by the GTK3 spike (port/spike/p0/compat/windows.h).

#pragma once

#include <cstring>

namespace npp_compat {

// Minimal replacement for the MSVC _itoa(): converts an integer into a string and returns
// the number of characters written (the terminating NUL is not counted).
inline int itoa(int value, char* buffer, int base)
{
	char temporary[32];
	int index = 0;

	const bool negative = value < 0 && base == 10;
	unsigned int magnitude = negative ? static_cast<unsigned int>(-value) : static_cast<unsigned int>(value);

	do
	{
		const unsigned int digit = magnitude % static_cast<unsigned int>(base);
		magnitude /= static_cast<unsigned int>(base);
		temporary[index++] = static_cast<char>(digit < 10 ? '0' + digit : 'A' + digit - 10);
	} while (magnitude != 0);

	if (negative)
		temporary[index++] = '-';

	char* out = buffer;
	while (index > 0)
		*out++ = temporary[--index];
	*out = '\0';
	return static_cast<int>(out - buffer);
}

}  // namespace npp_compat

#define _itoa npp_compat::itoa
