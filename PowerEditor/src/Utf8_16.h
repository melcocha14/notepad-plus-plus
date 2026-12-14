// Utf8_16.h
// Copyright (C) 2002 Scott Kirkwood
//
// Permission to use, copy, modify, distribute and sell this code
// and its documentation for any purpose is hereby granted without fee,
// provided that the above copyright notice appear in all copies or
// any derived copies.  Scott Kirkwood makes no representations
// about the suitability of this software for any purpose.
// It is provided "as is" without express or implied warranty.
//
// Notes: Used the UTF information I found at:
//   http://www.cl.cam.ac.uk/~mgk25/unicode.html
////////////////////////////////////////////////////////////////////////////////
// 
// Modificated 2006 Jens Lorenz
// 
// - Clean up the sources
// - Removing UCS-Bug in Utf8_Iter
// - Add convert function in Utf8_16_Write
////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef _WIN32
#include "Parameters.h"
#else
// Linux port: Parameters.h (and the NppConstants.h / Common.h chain it pulls
// in) is not portable yet, and Utf8_16 needs from it only the UniMode enum and
// the UCHAR type. Both are defined below with spellings and values identical
// to MISC/Common/NppConstants.h, so this module compiles on its own.
//
// KNOWN LIMIT: once NppConstants.h becomes includable on Linux, this local
// enum must be dropped in favour of #include "NppConstants.h" -- a translation
// unit that includes both Parameters.h and this header would otherwise see two
// different "enum UniMode" definitions.

// Same spellings and widths as the seam's npp_compat.h typedefs (unsigned int
// DWORD/UINT, unsigned char UCHAR); identical typedefs in one translation unit
// are legal C++, so both headers may appear in the same TU later.
typedef unsigned char UCHAR; // BYTE
typedef unsigned int DWORD;  // file error state of Utf8_16_Write
typedef unsigned int UINT;   // astral code point accumulator (surrogate join)

// Win32 "no error" value, used for the file error state of Utf8_16_Write.
// The seam does not define it yet; keep in sync when it does.
#ifndef NO_ERROR
#define NO_ERROR 0
#endif

// Win32 error code the Windows Win32_IO_File body stores when it cannot reach
// the file; kept as the same numeric value on Linux.
#ifndef ERROR_FILE_NOT_FOUND
#define ERROR_FILE_NOT_FOUND 2
#endif

// MSVC's array element count, used by the ring buffers below.
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof(*(a)))
#endif

// Values copied verbatim from PowerEditor/src/MISC/Common/NppConstants.h.
enum UniMode
{
	uni8Bit       = 0,  // ANSI
	uniUTF8       = 1,  // UTF-8 with BOM
	uni16BE       = 2,  // UTF-16 Big Endian with BOM
	uni16LE       = 3,  // UTF-16 Little Endian with BOM
	uniUTF8_NoBOM = 4,  // UTF-8 without BOM
	uni7Bit       = 5,  // 0 - 127 ASCII
	uni16BE_NoBOM = 6,  // UTF-16 Big Endian without BOM
	uni16LE_NoBOM = 7,  // UTF-16 Little Endian without BOM
	uniEnd
};
#endif

#ifdef _MSC_VER
#pragma warning(disable: 4514) // nreferenced inline function has been removed
#endif

#include <memory>
#ifdef _WIN32
#include "FileInterface.h"
#else
// Linux port: MISC/Common/FileInterface.h still requires the Windows SDK
// surface (CreateFileW, GENERIC_READ, INVALID_FILE_ATTRIBUTES, ...) and is
// not portable yet. Utf8_16_Write needs only the narrow interface below, so
// the header forward-declares the class here and completes it in Utf8_16.cpp
// with a DOCUMENTED STUB (see the definition there): the only way to obtain an
// instance through Utf8_16 is Utf8_16_Write::openFile(), whose Linux branch
// never opens anything and reports ERROR_FILE_NOT_FOUND, so isOpened() is
// always false and write() is unreachable. When FileInterface.h becomes
// portable, delete the stub and restore the #include above. The
// std::unique_ptr member below is valid with an incomplete type because
// ~Utf8_16_Write() is defined in Utf8_16.cpp, where the type is complete.
class Win32_IO_File;
#endif


class Utf8_16 {
public:
	typedef unsigned short utf16; // 16 bits
	typedef UCHAR utf8; // 8 bits
	typedef UCHAR ubyte;
	static const utf8 k_Boms[uniEnd][3];
};

// Reads UTF-16 and outputs UTF-8
class Utf16_Iter : public Utf8_16 {
public:
	enum eState {
	    eStart,
		eSurrogate
	};

	Utf16_Iter();
	void reset();
	void set(const ubyte* pBuf, size_t nLen, UniMode eEncoding);
	bool get(utf8 *c);
	void operator++();
	eState getState() { return m_eState; }
        // Utf8_16::read always consumes two bytes,
        // thus the bool operator checks if m_pRead is less than m_pEnd by two bytes.
	operator bool() { return (m_pRead + 1 < m_pEnd) || (m_out1st != m_outLst); }

protected:
	void read();
	void pushout(ubyte c);

protected:
	UniMode m_eEncoding;
	eState m_eState;
	utf8 m_out [16];
	int m_out1st;
	int m_outLst;
	utf16 m_nCur16;
	utf16 m_highSurrogate;
	const ubyte* m_pBuf;
	const ubyte* m_pRead;
	const ubyte* m_pEnd;
};

// Reads UTF-8 and outputs UTF-16
class Utf8_Iter : public Utf8_16 {
public:
	Utf8_Iter();
	void reset();
	void set(const ubyte* pBuf, size_t nLen, UniMode eEncoding);
	bool get(utf16* c);
	bool canGet() const { return m_out1st != m_outLst; }
	void toStart();
	void operator++();
	operator bool() { return (m_pRead < m_pEnd) || (m_out1st != m_outLst); }

protected:
	enum eState {eStart, eFollow};
	void pushout(utf16 c);
protected:
	UniMode m_eEncoding;
	eState m_eState;
	int m_code;
	int m_count;
	utf16 m_out [4];
	int m_out1st, m_outLst;
	const ubyte* m_pBuf;
	const ubyte* m_pRead;
	const ubyte* m_pEnd;
};

// Reads UTF16 and outputs UTF8
enum u78 {utf8NoBOM=0, ascii7bits=1, ascii8bits=2};
class Utf8_16_Read : public Utf8_16 {
public:
	Utf8_16_Read() {}
	~Utf8_16_Read();

	size_t convert(char* buf, size_t len);
	const char* getNewBuf() const { return (const char*) m_pNewBuf; }
	size_t getNewSize() const { return m_nNewBufSize; }

	UniMode getEncoding() const { return m_eEncoding; }
    static UniMode determineEncodingFromBOM(const unsigned char *buf, size_t bufLen);

protected:
	void determineEncoding();

	u78 utf8_7bits_8bits();
private:
	UniMode         m_eEncoding = uni8Bit;
	ubyte*          m_pBuf = nullptr;
	ubyte*          m_pNewBuf = nullptr;
	// size of the new buffer
	size_t          m_nNewBufSize = 0;
	// size of the previously allocated buffer (if != 0)
	size_t          m_nAllocatedBufSize = 0;
	size_t			m_nSkip = 0;
	bool            m_bFirstRead = true;
	size_t          m_nLen = 0;
	Utf16_Iter      m_Iter16;
};

// Read in a UTF-8 buffer and write out to UTF-16 or UTF-8
class Utf8_16_Write : public Utf8_16 {
public:
	Utf8_16_Write();
	~Utf8_16_Write();

	void setEncoding(UniMode eType);

	bool openFile(const wchar_t *name);
	bool writeFile(const void* p, size_t _size);
	void closeFile();

	size_t convert(char* p, size_t _size);
	char* getNewBuf() { return reinterpret_cast<char*>(m_pNewBuf); }

	DWORD getLastFileErrorState() { return m_dwLastFileError; }

protected:
	UniMode m_eEncoding;
	std::unique_ptr<Win32_IO_File> m_pFile;
	ubyte* m_pNewBuf;
	size_t m_nBufSize;
	bool m_bFirstWrite;
	DWORD m_dwLastFileError;
};
