// GTK4 feasibility gate for the native Linux port of Notepad++.
//
// Backend under test
// ------------------
//   repository : https://github.com/bugaevc/scintilla   (branch "gtk4")
//   commit     : 3ba9b8f09851b60180ce57ee908c6eb57c751368
//   license    : License.txt - "Permission to use, copy, modify, and distribute this
//                software and its documentation for any purpose and without fee ..."
//                (the same permissive license the vendored scintilla/lexilla trees use)
//   built with : scintilla/gtk4/makefile, target "shared"  -> bin/libscintilla.so
//
// The GTK3 widget API of the vendored tree (ScintillaObject / SCINTILLA_OBJECT /
// scintilla_object_send_message) does NOT exist in the GTK4 port.  The port exposes a
// GObject widget "ScintillaView" (gtk4/ScintillaView.h) with the generic message funnel
// scintilla_view_send_message() and the lexer setter scintilla_view_set_lexer().
//
// The Notepad++ styling pipeline is reproduced here directly from stylers.model.xml and
// langs.model.xml, following Notepad++'s own rules:
//   - colours:      PowerEditor/src/Parameters.cpp:5497-5508 (hexStrVal + RGB() layout)
//   - font flags:   PowerEditor/src/MISC/Common/NppConstants.h:305-310 (FONTSTYLE_*)
//   - application:  PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:869-898
//
// Usage
//   gtk4_gate --checks                 run checks 1..9 in a realised GTK4 window
//   gtk4_gate --large-file <path>      run check 10 (load a huge file)
//   gtk4_gate --make-big-file <path> <bytes>
//                                       write a deterministic text file for check 10
//
// Every check prints one line:  <VERDICT>  <n>  <label>  ::  <exact observation>

#include <gtk/gtk.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

// The widget type is declared by ScintillaView.h, which needs the GTK headers; the
// forward declaration keeps this translation unit readable on its own as well.
struct _ScintillaView;
typedef struct _ScintillaView ScintillaView;

#include "ScintillaView.h"

#include "Scintilla.h"
#include "SciLexer.h"
#include "ILexer.h"
#include "Lexilla.h"

// ---------------------------------------------------------------------------
// paths of the read-only inputs (Notepad++ tree)
// ---------------------------------------------------------------------------

#ifndef NPP_SRC
#define NPP_SRC "../../../PowerEditor/src"
#endif

#ifndef NPP_STYLERS_XML
#define NPP_STYLERS_XML NPP_SRC "/stylers.model.xml"
#endif

#ifndef NPP_LANGS_XML
#define NPP_LANGS_XML NPP_SRC "/langs.model.xml"
#endif

static const char* const PROBE_TOKEN = "return npp_probe_total";

// ---------------------------------------------------------------------------
// tiny check harness
// ---------------------------------------------------------------------------

static int g_failures = 0;

static void report(const char* verdict, int number, const char* label, const char* observation)
{
	std::printf("%-13s %2d  %-56s :: %s\n", verdict, number, label, observation);
	std::fflush(stdout);
	if (std::strcmp(verdict, "FAIL") == 0)
		++g_failures;
}

static void pass(int number, const char* label, const char* observation)
{
	report("PASS", number, label, observation);
}

static void fail(int number, const char* label, const char* observation)
{
	report("FAIL", number, label, observation);
}

static void notTestable(int number, const char* label, const char* observation)
{
	report("NOT-TESTABLE", number, label, observation);
}

// ---------------------------------------------------------------------------
// small helpers (C style on purpose: the gate must not depend on the C++
// standard library, so that it can be built against the bare GTK4 headers)
// ---------------------------------------------------------------------------

// Reads a whole file into a NUL terminated buffer.  The caller frees it.
static char* readWholeFile(const char* path, long* sizeOut)
{
	const int fd = ::open(path, O_RDONLY);
	if (fd < 0)
		return NULL;

	long capacity = 1 << 16;
	long size = 0;
	char* buffer = static_cast<char*>(std::malloc(static_cast<size_t>(capacity)));
	if (!buffer)
	{
		::close(fd);
		return NULL;
	}

	for (;;)
	{
		if (size + 1 >= capacity)
		{
			const long grown = capacity * 2;
			char* bigger = static_cast<char*>(std::realloc(buffer, static_cast<size_t>(grown)));
			if (!bigger)
			{
				std::free(buffer);
				::close(fd);
				return NULL;
			}
			buffer = bigger;
			capacity = grown;
		}
		const ssize_t got = ::read(fd, buffer + size, static_cast<size_t>(capacity - size - 1));
		if (got <= 0)
			break;
		size += static_cast<long>(got);
	}
	buffer[size] = '\0';
	::close(fd);
	if (sizeOut)
		*sizeOut = size;
	return buffer;
}

static double nowSeconds()
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) / 1e9;
}

// Peak resident set size of this process, in kB (VmHWM of /proc/self/status).
static long peakRssKb()
{
	char buffer[4096];
	const int fd = ::open("/proc/self/status", O_RDONLY);
	if (fd < 0)
		return -1;
	const ssize_t got = ::read(fd, buffer, sizeof(buffer) - 1);
	::close(fd);
	if (got <= 0)
		return -1;
	buffer[got] = '\0';
	const char* at = std::strstr(buffer, "VmHWM:");
	if (!at)
		return -1;
	return std::atol(at + 6);
}

// ---------------------------------------------------------------------------
// Notepad++ style model, parsed from stylers.model.xml / langs.model.xml
// ---------------------------------------------------------------------------

// Mirror of Notepad++'s FontStyle enum.
// PowerEditor/src/MISC/Common/NppConstants.h:305-310
#define FONTSTYLE_NONE 0
#define FONTSTYLE_BOLD 1       /* bit 0 */
#define FONTSTYLE_ITALIC 2     /* bit 1 */
#define FONTSTYLE_UNDERLINE 4  /* bit 2 */

// Mirror of Notepad++'s STYLE_NOT_USED and COLORSTYLE_* flags.
// PowerEditor/src/MISC/Common/NppConstants.h:312-316
#define STYLE_NOT_USED (-1)
#define COLORSTYLE_FOREGROUND 0x01
#define COLORSTYLE_BACKGROUND 0x02
#define COLORSTYLE_ALL (COLORSTYLE_FOREGROUND | COLORSTYLE_BACKGROUND)

#define MAX_STYLES 256
#define MAX_LEXERS 96

struct Style
{
	char name[64];
	int styleID;
	int fgColor;      /* COLORREF / IP RGB (0x00BBGGRR) */
	int bgColor;
	int colorStyle;
	char fontName[64];
	int fontStyle;
	int fontSize;
	int hasForeground;
	int hasBackground;
};

struct LexerSet
{
	char name[64];
	Style styles[MAX_STYLES];
	int count;
};

struct StyleSheet
{
	Style global[MAX_STYLES];
	int globalCount;
	LexerSet lexers[MAX_LEXERS];
	int lexerCount;
};

// Mirror of Notepad++'s strVal()/hexStrVal().
// PowerEditor/src/Parameters.cpp:658-676
static int hexStrVal(const char* text)
{
	if (!text || !text[0])
		return 0;
	char* end = NULL;
	const int result = static_cast<int>(std::strtol(text, &end, 16));
	if (end && *end != '\0')
		return -1;
	return result;
}

// Mirror of Notepad++'s colour computation for fgColor/bgColor.
// PowerEditor/src/Parameters.cpp:5497-5508
// Windows COLORREF (and Scintilla's IP RGB) layout is 0x00BBGGRR, so:
//   red -> bits 0-7, green -> bits 8-15, blue -> bits 16-23
static int colorFromHex(const char* hex)
{
	const int result = hexStrVal(hex);
	const int red = (result >> 16) & 0xFF;
	const int green = (result >> 8) & 0xFF;
	const int blue = result & 0xFF;
	return (red | (green << 8) | (blue << 16)) | (result & 0xFF000000);
}

// Extracts the value of the attribute `name` out of the tag text [begin, end).
static int attributeValue(const char* begin, const char* end, const char* name,
	char* out, int outSize)
{
	if (!begin || !end || !name || !out || outSize <= 0)
		return 0;
	out[0] = '\0';

	const size_t nameLength = std::strlen(name);
	for (const char* at = begin; at + nameLength < end; ++at)
	{
		if (std::strncmp(at, name, nameLength) != 0)
			continue;
		// The attribute name must be preceded by white space and followed by '='.
		if (at == begin || !(at[-1] == ' ' || at[-1] == '\t' || at[-1] == '\n' || at[-1] == '\r'))
			continue;
		const char* after = at + nameLength;
		while (after < end && (*after == ' ' || *after == '\t'))
			++after;
		if (after >= end || *after != '=')
			continue;
		++after;
		while (after < end && (*after == ' ' || *after == '\t'))
			++after;
		if (after >= end || *after != '"')
			continue;
		++after;
		int written = 0;
		while (after < end && *after != '"' && written < outSize - 1)
			out[written++] = *after++;
		out[written] = '\0';
		return 1;
	}
	return 0;
}

static void parseStyleTag(const char* begin, const char* end, Style* style)
{
	char raw[64];

	std::memset(style, 0, sizeof(*style));
	style->styleID = STYLE_NOT_USED;
	style->fgColor = STYLE_NOT_USED;
	style->bgColor = STYLE_NOT_USED;
	style->colorStyle = COLORSTYLE_ALL;
	style->fontStyle = STYLE_NOT_USED;
	style->fontSize = STYLE_NOT_USED;

	attributeValue(begin, end, "name", style->name, sizeof(style->name));
	if (attributeValue(begin, end, "styleID", raw, sizeof(raw)))
	{
		style->styleID = std::atoi(raw);
		if (style->styleID < 0)
			style->styleID = STYLE_NOT_USED;
	}
	if (attributeValue(begin, end, "fgColor", raw, sizeof(raw)))
	{
		style->fgColor = colorFromHex(raw);
		style->hasForeground = 1;
	}
	if (attributeValue(begin, end, "bgColor", raw, sizeof(raw)))
	{
		style->bgColor = colorFromHex(raw);
		style->hasBackground = 1;
	}
	if (attributeValue(begin, end, "colorStyle", raw, sizeof(raw)))
		style->colorStyle = std::atoi(raw);
	attributeValue(begin, end, "fontName", style->fontName, sizeof(style->fontName));
	if (attributeValue(begin, end, "fontStyle", raw, sizeof(raw)))
		style->fontStyle = std::atoi(raw);
	if (attributeValue(begin, end, "fontSize", raw, sizeof(raw)))
		style->fontSize = std::atoi(raw);
}

// Parses the <GlobalStyles> and <LexerStyles> sections of a Notepad++ styles XML.
// Returns 0 on success, -1 on failure (error text in errorText).
static int loadStyleSheet(const char* path, StyleSheet* sheet, char* errorText, int errorSize)
{
	long size = 0;
	char* xml = readWholeFile(path, &size);
	if (!xml)
	{
		std::snprintf(errorText, static_cast<size_t>(errorSize), "cannot read %s", path);
		return -1;
	}

	std::memset(sheet, 0, sizeof(*sheet));

	// <GlobalStyles> ... </GlobalStyles>
	const char* globalBegin = std::strstr(xml, "<GlobalStyles>");
	if (globalBegin)
	{
		const char* globalEnd = std::strstr(globalBegin, "</GlobalStyles>");
		if (!globalEnd)
			globalEnd = xml + size;
		const char* at = globalBegin;
		while ((at = std::strstr(at, "<WidgetStyle")) != NULL && at < globalEnd)
		{
			const char* tagEnd = std::strchr(at, '>');
			if (!tagEnd || tagEnd > globalEnd)
				break;
			Style style;
			parseStyleTag(at, tagEnd, &style);
			if (style.styleID != STYLE_NOT_USED && sheet->globalCount < MAX_STYLES)
				sheet->global[sheet->globalCount++] = style;
			at = tagEnd + 1;
		}
	}

	// <LexerStyles> ... </LexerStyles>
	const char* lexersBegin = std::strstr(xml, "<LexerStyles>");
	if (lexersBegin)
	{
		const char* at = lexersBegin;
		while ((at = std::strstr(at, "<LexerType")) != NULL)
		{
			const char* tagEnd = std::strchr(at, '>');
			if (!tagEnd)
				break;
			LexerSet set;
			std::memset(&set, 0, sizeof(set));
			attributeValue(at, tagEnd, "name", set.name, sizeof(set.name));

			// The styles of this lexer run until </LexerType>.
			const char* setEnd = std::strstr(tagEnd, "</LexerType>");
			if (!setEnd)
				setEnd = xml + size;

			const char* styleAt = tagEnd;
			while ((styleAt = std::strstr(styleAt, "<WordsStyle")) != NULL && styleAt < setEnd)
			{
				const char* styleEnd = std::strchr(styleAt, '>');
				if (!styleEnd || styleEnd > setEnd)
					break;
				Style style;
				parseStyleTag(styleAt, styleEnd, &style);
				if (style.styleID != STYLE_NOT_USED && set.count < MAX_STYLES)
					set.styles[set.count++] = style;
				styleAt = styleEnd + 1;
			}

			if (set.name[0] != '\0' && sheet->lexerCount < MAX_LEXERS)
				sheet->lexers[sheet->lexerCount++] = set;
			at = setEnd;
		}
	}

	std::free(xml);

	if (sheet->globalCount == 0 && sheet->lexerCount == 0)
	{
		std::snprintf(errorText, static_cast<size_t>(errorSize),
			"%s: no <GlobalStyles> or <LexerStyles> entries found", path);
		return -1;
	}
	return 0;
}

static const Style* globalStyle(const StyleSheet* sheet, int styleID)
{
	int i = 0;
	for (; i < sheet->globalCount; ++i)
	{
		if (sheet->global[i].styleID == styleID)
			return &sheet->global[i];
	}
	return NULL;
}

static const LexerSet* lexerSet(const StyleSheet* sheet, const char* name)
{
	int i = 0;
	for (; i < sheet->lexerCount; ++i)
	{
		if (std::strcmp(sheet->lexers[i].name, name) == 0)
			return &sheet->lexers[i];
	}
	return NULL;
}

static const Style* lexerStyle(const StyleSheet* sheet, const char* lexerName, int styleID)
{
	const LexerSet* set = lexerSet(sheet, lexerName);
	if (!set)
		return NULL;
	int i = 0;
	for (; i < set->count; ++i)
	{
		if (set->styles[i].styleID == styleID)
			return &set->styles[i];
	}
	return NULL;
}

// ---------------------------------------------------------------------------
// the keyword lists of one language, from langs.model.xml
// ---------------------------------------------------------------------------

#define MAX_KEYWORD_LISTS 8

struct KeywordList
{
	char name[32];
	char* text;
};

// Extracts the <Keywords name="..."> texts of one <Language name="...">.
// Returns the number of lists found.
static int loadKeywordLists(const char* path, const char* language,
	KeywordList* lists, int maxLists, char* errorText, int errorSize)
{
	long size = 0;
	char* xml = readWholeFile(path, &size);
	if (!xml)
	{
		std::snprintf(errorText, static_cast<size_t>(errorSize), "cannot read %s", path);
		return 0;
	}

	char languageTag[128];
	std::snprintf(languageTag, sizeof(languageTag), "<Language name=\"%s\"", language);
	const char* languageBegin = std::strstr(xml, languageTag);
	if (!languageBegin)
	{
		std::snprintf(errorText, static_cast<size_t>(errorSize),
			"%s: no <Language name=\"%s\">", path, language);
		std::free(xml);
		return 0;
	}
	const char* languageEnd = std::strstr(languageBegin, "</Language>");
	if (!languageEnd)
		languageEnd = xml + size;

	int found = 0;
	const char* at = languageBegin;
	while (found < maxLists && (at = std::strstr(at, "<Keywords")) != NULL && at < languageEnd)
	{
		const char* tagEnd = std::strchr(at, '>');
		if (!tagEnd || tagEnd > languageEnd)
			break;
		const char* contentEnd = std::strstr(tagEnd, "</Keywords>");
		if (!contentEnd || contentEnd > languageEnd)
			break;

		KeywordList* list = &lists[found];
		std::memset(list, 0, sizeof(*list));
		attributeValue(at, tagEnd, "name", list->name, sizeof(list->name));

		const size_t length = static_cast<size_t>(contentEnd - tagEnd - 1);
		list->text = static_cast<char*>(std::malloc(length + 1));
		if (!list->text)
			break;
		std::memcpy(list->text, tagEnd + 1, length);
		list->text[length] = '\0';
		++found;

		at = contentEnd + 1;
	}

	std::free(xml);
	return found;
}

// ---------------------------------------------------------------------------
// Scintilla message helpers
// ---------------------------------------------------------------------------

static gintptr send(ScintillaView* view, unsigned int message, guintptr wParam, gintptr lParam)
{
	return scintilla_view_send_message(view, message, wParam, lParam);
}

// Reads the document range [start, end) into buffer (NUL terminated).
// Scintilla 4 and later changed SCI_GETTEXT: the destination address is passed in lParam,
// wParam is the number of characters, and the text is always taken from the start of the
// document.  SCI_GETTEXTRANGE is the API that addresses an arbitrary range, and
// SCI_GETSELECTIONTEXT does not exist any more.
static void readRange(ScintillaView* view, long start, long end, char* buffer, size_t bufferSize)
{
	if (bufferSize == 0)
		return;
	buffer[0] = '\0';
	if (end <= start)
		return;

	Sci_TextRange range;
	range.chrg.cpMin = static_cast<Sci_PositionCR>(start);
	range.chrg.cpMax = static_cast<Sci_PositionCR>(end);
	range.lpstrText = buffer;
	send(view, SCI_GETTEXTRANGE, 0, reinterpret_cast<gintptr>(&range));
}

// Mirrors Notepad++'s setSpecialStyle().
// PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:869-898
static void applyStyle(ScintillaView* view, const Style* style)
{
	const guintptr id = static_cast<guintptr>(style->styleID);

	if (style->colorStyle & COLORSTYLE_FOREGROUND)
		send(view, SCI_STYLESETFORE, id, static_cast<gintptr>(style->fgColor));
	if (style->colorStyle & COLORSTYLE_BACKGROUND)
		send(view, SCI_STYLESETBACK, id, static_cast<gintptr>(style->bgColor));
	if (style->fontName[0] != '\0')
		send(view, SCI_STYLESETFONT, id, reinterpret_cast<gintptr>(style->fontName));
	if (style->fontStyle != STYLE_NOT_USED)
	{
		send(view, SCI_STYLESETBOLD, id, style->fontStyle & FONTSTYLE_BOLD);
		send(view, SCI_STYLESETITALIC, id, style->fontStyle & FONTSTYLE_ITALIC);
		send(view, SCI_STYLESETUNDERLINE, id, style->fontStyle & FONTSTYLE_UNDERLINE);
	}
	if (style->fontSize > 0)
		send(view, SCI_STYLESETSIZE, id, style->fontSize);
}

// Peeks an interface of a GType.  g_type_interface_peek() wants the instance class,
// not the type, so the class is looked up first.
static GTypeInterface* peekInterface(GType type, GType interfaceType)
{
	GTypeClass* klass = static_cast<GTypeClass*>(g_type_class_peek(type));
	if (!klass)
		return NULL;
	return static_cast<GTypeInterface*>(
		g_type_interface_peek(static_cast<gpointer>(klass), interfaceType));
}

// ---------------------------------------------------------------------------
// the checks
// ---------------------------------------------------------------------------

struct Gate
{
	ScintillaView* view;
	GtkWidget* window;
	const char* text;
	size_t textLength;
};

static void checkWidgetAndText(Gate* gate)
{
	static const char text[] = "int main() {\n\treturn npp_probe_total;\n}\n";
	gate->text = text;
	gate->textLength = std::strlen(text);

	send(gate->view, SCI_SETTEXT, 0, reinterpret_cast<gintptr>(text));
	const gintptr length = send(gate->view, SCI_GETLENGTH, 0, 0);
	const gsize apiLength = scintilla_view_get_text_length(gate->view);

	char observation[512];
	if (length == static_cast<gintptr>(gate->textLength) && apiLength == gate->textLength)
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_GETLENGTH=%lld, scintilla_view_get_text_length=%llu, byte length of the loaded text=%llu, "
			"widget type=%s",
			static_cast<long long>(length), static_cast<unsigned long long>(apiLength),
			static_cast<unsigned long long>(gate->textLength), g_type_name(G_OBJECT_TYPE(gate->view)));
		pass(1, "widget constructs, text loads, SCI_GETLENGTH matches", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_GETLENGTH=%lld, scintilla_view_get_text_length=%llu, expected=%llu",
			static_cast<long long>(length), static_cast<unsigned long long>(apiLength),
			static_cast<unsigned long long>(gate->textLength));
		fail(1, "widget constructs, text loads, SCI_GETLENGTH matches", observation);
	}
}

static void checkLexing(Gate* gate, const KeywordList* keywords, int keywordCount)
{
	char observation[1024];

	// The Lexilla lexer is created through the very same CreateLexer() entry point that
	// Notepad++ reaches through NPPM_CREATELEXER.
	Scintilla::ILexer5* lexer = CreateLexer("cpp");
	if (!lexer)
	{
		fail(2, "Lexilla ILexer5 loads at run time, keyword gets a non-default style",
			"CreateLexer(\"cpp\") returned null - the GTK4 backend cannot host a Lexilla ILexer5");
		return;
	}

	scintilla_view_set_lexer(gate->view, lexer);
	const gintptr lexerId = send(gate->view, SCI_GETLEXER, 0, 0);
	if (lexerId != SCLEX_CPP)
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_GETLEXER=%lld, expected SCLEX_CPP=%d", static_cast<long long>(lexerId), SCLEX_CPP);
		fail(2, "Lexilla ILexer5 loads at run time, keyword gets a non-default style", observation);
		return;
	}

	// The Lexilla C/C++ lexer carries no keyword list of its own; Notepad++ hands the
	// keywords over with SCI_SETKEYWORDS (PowerEditor/src/ScintillaComponent/
	// ScintillaEditView.cpp:1270-1276).
	//   word list 0 <- instruction words (SCE_C_WORD), 1 <- type words (SCE_C_WORD2),
	//   word list 3 <- global classes (SCE_C_GLOBALCLASS)
	struct Mapping
	{
		const char* keywordClass;
		int wordList;
	};
	static const Mapping mapping[] = {
		{ "instre1", 0 },
		{ "type1", 1 },
		{ "instre2", 3 },
	};

	int applied = 0;
	int i = 0;
	for (; i < keywordCount; ++i)
	{
		int m = 0;
		for (; m < 3; ++m)
		{
			if (std::strcmp(keywords[i].name, mapping[m].keywordClass) == 0 && keywords[i].text[0] != '\0')
			{
				send(gate->view, SCI_SETKEYWORDS, static_cast<guintptr>(mapping[m].wordList),
					reinterpret_cast<gintptr>(keywords[i].text));
				++applied;
				break;
			}
		}
	}

	send(gate->view, SCI_SETTEXT, 0, reinterpret_cast<gintptr>(gate->text));
	send(gate->view, SCI_COLOURISE, 0, -1);

	const char* probe = std::strstr(gate->text, PROBE_TOKEN);
	if (!probe)
	{
		fail(2, "Lexilla ILexer5 loads at run time, keyword gets a non-default style",
			"probe token \"return npp_probe_total\" not found in the loaded text");
		return;
	}
	const long offset = static_cast<long>(probe - gate->text);
	const gintptr style = send(gate->view, SCI_GETSTYLEAT, static_cast<guintptr>(offset), 0);

	if (style == SCE_C_WORD && style != 0)
	{
		std::snprintf(observation, sizeof(observation),
			"CreateLexer(\"cpp\") -> SCI_GETLEXER=%lld (SCLEX_CPP=%d), %d keyword list(s) applied with "
			"SCI_SETKEYWORDS, byte %ld (\"return\"): SCI_GETSTYLEAT=%lld = SCE_C_WORD=%d (non-default)",
			static_cast<long long>(lexerId), SCLEX_CPP, applied, offset,
			static_cast<long long>(style), SCE_C_WORD);
		pass(2, "Lexilla ILexer5 loads at run time, keyword gets a non-default style", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"byte %ld (\"return\"): SCI_GETSTYLEAT=%lld, expected SCE_C_WORD=%d",
			offset, static_cast<long long>(style), SCE_C_WORD);
		fail(2, "Lexilla ILexer5 loads at run time, keyword gets a non-default style", observation);
	}
}

static void checkMarginsAndMarkers(Gate* gate)
{
	char observation[512];

	send(gate->view, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
	send(gate->view, SCI_SETMARGINWIDTHN, 0, 60);

	const gintptr marginType = send(gate->view, SCI_GETMARGINTYPEN, 0, 0);
	const int markerNumber = 5;
	const gintptr markerBit = 1LL << markerNumber;
	const gintptr previous = send(gate->view, SCI_MARKERADD, 3, markerNumber);
	const gintptr mask = send(gate->view, SCI_MARKERGET, 3, 0);

	if (marginType == SC_MARGIN_NUMBER && (mask & markerBit) != 0)
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_GETMARGINTYPEN(0)=%lld (SC_MARGIN_NUMBER=%d), SCI_MARKERADD(line 3, marker %d) previous "
			"mask=%lld, SCI_MARKERGET(line 3)=%lld bit5=%lld set",
			static_cast<long long>(marginType), SC_MARGIN_NUMBER, markerNumber,
			static_cast<long long>(previous), static_cast<long long>(mask),
			static_cast<long long>(markerBit));
		pass(3, "number margin + SCI_MARKERADD / SCI_MARKERGET round-trip", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_GETMARGINTYPEN(0)=%lld, SCI_MARKERGET(line 3)=%lld",
			static_cast<long long>(marginType), static_cast<long long>(mask));
		fail(3, "number margin + SCI_MARKERADD / SCI_MARKERGET round-trip", observation);
	}
}

static void checkAnnotations(Gate* gate)
{
	char observation[512];
	static const char annotation[] = "npp gtk4 gate annotation";

	send(gate->view, SCI_ANNOTATIONSETTEXT, 3, reinterpret_cast<gintptr>(annotation));

	char buffer[512];
	std::memset(buffer, 0, sizeof(buffer));
	const gintptr length = send(gate->view, SCI_ANNOTATIONGETTEXT, 3, reinterpret_cast<gintptr>(buffer));

	if (length > 0 && std::strcmp(buffer, annotation) == 0)
	{
		std::snprintf(observation, sizeof(observation),
			"set=\"%s\", SCI_ANNOTATIONGETTEXT returned \"%s\" (length %lld)",
			annotation, buffer, static_cast<long long>(length));
		pass(4, "SCI_ANNOTATIONSETTEXT / SCI_ANNOTATIONGETTEXT round-trip", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"set=\"%s\", got=\"%s\" (length %lld)", annotation, buffer, static_cast<long long>(length));
		fail(4, "SCI_ANNOTATIONSETTEXT / SCI_ANNOTATIONGETTEXT round-trip", observation);
	}
}

static void checkColoursFromNotepadPlusPlus(Gate* gate, const StyleSheet* sheet)
{
	char observation[1024];

	// GlobalStyles: only the predefined Scintilla styles are applied, exactly like
	// Notepad++ does for the widget styles.
	int globalApplied = 0;
	int i = 0;
	for (; i < sheet->globalCount; ++i)
	{
		const Style* style = &sheet->global[i];
		if (style->styleID < STYLE_DEFAULT || style->styleID > STYLE_LASTPREDEFINED)
			continue;
		applyStyle(gate->view, style);
		++globalApplied;
	}

	// The cpp lexer styles.
	const LexerSet* set = lexerSet(sheet, "cpp");
	int lexerApplied = 0;
	if (set)
	{
		int j = 0;
		for (; j < set->count; ++j)
		{
			applyStyle(gate->view, &set->styles[j]);
			++lexerApplied;
		}
	}

	const Style* wordStyle = lexerStyle(sheet, "cpp", SCE_C_WORD);
	if (!wordStyle)
	{
		std::snprintf(observation, sizeof(observation),
			"no WordsStyle with styleID=%d for lexer \"cpp\"", SCE_C_WORD);
		fail(5, "Notepad++ stylers.model.xml colours reach SCI_STYLEGETFORE", observation);
		return;
	}
	const gintptr fore = send(gate->view, SCI_STYLEGETFORE, static_cast<guintptr>(SCE_C_WORD), 0);

	const Style* defaultStyle = globalStyle(sheet, STYLE_DEFAULT);
	gintptr defaultFore = -1;
	char defaultDetail[256];
	defaultDetail[0] = '\0';
	if (defaultStyle)
	{
		defaultFore = send(gate->view, SCI_STYLEGETFORE, static_cast<guintptr>(STYLE_DEFAULT), 0);
		std::snprintf(defaultDetail, sizeof(defaultDetail),
			"SCI_STYLEGETFORE(STYLE_DEFAULT)=%lld (0x%08llX), XML fgColor=%d (0x%08X)",
			static_cast<long long>(defaultFore), static_cast<unsigned long long>(defaultFore),
			defaultStyle->fgColor, static_cast<unsigned>(defaultStyle->fgColor));
	}
	else
	{
		std::snprintf(defaultDetail, sizeof(defaultDetail),
			"no GlobalStyles WidgetStyle with styleID=STYLE_DEFAULT");
	}

	const int foreOk = fore == static_cast<gintptr>(wordStyle->fgColor);
	const int defaultOk = !defaultStyle || defaultFore == static_cast<gintptr>(defaultStyle->fgColor);

	if (foreOk && defaultOk)
	{
		std::snprintf(observation, sizeof(observation),
			"%d GlobalStyles + %d cpp styles applied; SCI_STYLEGETFORE(SCE_C_WORD=%d)=%lld (0x%08llX) == XML "
			"fgColor of WordsStyle \"%s\"=%d (0x%08X); %s",
			globalApplied, lexerApplied, SCE_C_WORD, static_cast<long long>(fore),
			static_cast<unsigned long long>(fore), wordStyle->name, wordStyle->fgColor,
			static_cast<unsigned>(wordStyle->fgColor), defaultDetail);
		pass(5, "Notepad++ stylers.model.xml colours reach SCI_STYLEGETFORE", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_STYLEGETFORE(SCE_C_WORD)=%lld (0x%08llX) vs XML fgColor=%d (0x%08X); %s",
			static_cast<long long>(fore), static_cast<unsigned long long>(fore),
			wordStyle->fgColor, static_cast<unsigned>(wordStyle->fgColor), defaultDetail);
		fail(5, "Notepad++ stylers.model.xml colours reach SCI_STYLEGETFORE", observation);
	}
}

static void checkInputMethod(Gate* gate)
{
	// The port keeps a GtkIMContext as a member of the widget and wires it to the key
	// controller.  The input-hints / input-purpose properties of ScintillaView are stored
	// *in that IM context* (gtk4/ScintillaView.cxx:2058-2090), so a successful round-trip
	// through them proves that a live GtkIMContext is attached to the widget.
	const GtkInputHints hints = static_cast<GtkInputHints>(
		GTK_INPUT_HINT_SPELLCHECK | GTK_INPUT_HINT_WORD_COMPLETION);
	scintilla_view_set_input_hints(gate->view, hints);
	const GtkInputHints readBack = scintilla_view_get_input_hints(gate->view);
	const GtkInputPurpose purpose = scintilla_view_get_input_purpose(gate->view);
	const int focused = gtk_widget_get_can_focus(GTK_WIDGET(gate->view)) ? 1 : 0;

	char observation[1024];
	std::snprintf(observation, sizeof(observation),
		"no ibus round-trip attempted (out of scope); static evidence: GtkIMContext *im_context member "
		"(gtk4/ScintillaView.cxx:18), gtk_im_context_set_client_widget (gtk4/ScintillaView.cxx:420), "
		"gtk_event_controller_key_set_im_context (gtk4/ScintillaView.cxx:450), gtk_im_context_reset "
		"(gtk4/ScintillaView.cxx:913); programmatic evidence: scintilla_view_set_input_hints(%d) -> "
		"scintilla_view_get_input_hints()=%d (read back through the IM context), input-purpose=%d, "
		"gtk_widget_get_can_focus=%s",
		static_cast<int>(hints), static_cast<int>(readBack), static_cast<int>(purpose),
		focused ? "TRUE" : "FALSE");
	notTestable(6, "widget takes part in GTK4 input-method machinery", observation);
}

static void checkAccessibility(Gate* gate)
{
	const gboolean isAccessible = G_TYPE_CHECK_INSTANCE_TYPE(gate->view, gtk_accessible_get_type());
	GTypeInterface* textInterface = peekInterface(SCINTILLA_TYPE_VIEW, GTK_TYPE_ACCESSIBLE_TEXT);
	const GtkAccessibleRole role = gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(gate->view));

	const char* roleName = "other";
	if (role == GTK_ACCESSIBLE_ROLE_GENERIC)
		roleName = "GTK_ACCESSIBLE_ROLE_GENERIC";
	else if (role == GTK_ACCESSIBLE_ROLE_TEXT_BOX)
		roleName = "GTK_ACCESSIBLE_ROLE_TEXT_BOX";

	char observation[1024];
	if (isAccessible && textInterface != NULL)
	{
		std::snprintf(observation, sizeof(observation),
			"G_TYPE_CHECK_INSTANCE_TYPE(view, gtk_accessible_get_type())=TRUE (GtkWidget provides "
			"GtkAccessible in GTK4); the port additionally implements GtkAccessibleText "
			"(gtk4/ScintillaView.cxx:101-115, g_type_add_interface_static(GTK_TYPE_ACCESSIBLE_TEXT)); "
			"accessible role=%s; AT-SPI end-to-end is out of scope", roleName);
		pass(7, "widget implements the GTK4 GtkAccessible interface", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"G_TYPE_CHECK_INSTANCE_TYPE(view, gtk_accessible_get_type())=%s, GtkAccessibleText interface=%s, "
			"role=%s", isAccessible ? "TRUE" : "FALSE", textInterface ? "present" : "absent", roleName);
		fail(7, "widget implements the GTK4 GtkAccessible interface", observation);
	}
}

static void checkDragAndDrop(Gate* gate)
{
	// In GTK4 the drop destination is a GtkDropTarget *controller* attached to a widget
	// (there is no GtkDragDest any more), so the question is whether the backend attaches
	// such a controller (or implements the drag source interface) at all.
	int dropTargets = 0;
	int dragSources = 0;
	GListModel* controllers = gtk_widget_observe_controllers(GTK_WIDGET(gate->view));
	if (controllers)
	{
		const guint count = g_list_model_get_n_items(controllers);
		guint i = 0;
		for (; i < count; ++i)
		{
			gpointer item = g_list_model_get_item(controllers, i);
			if (item)
			{
				if (G_TYPE_CHECK_INSTANCE_TYPE(item, GTK_TYPE_DROP_TARGET))
					++dropTargets;
				if (G_TYPE_CHECK_INSTANCE_TYPE(item, GTK_TYPE_DRAG_SOURCE))
					++dragSources;
				g_object_unref(item);
			}
		}
		g_object_unref(controllers);
	}

	const GTypeInterface* dragSourceInterface = peekInterface(SCINTILLA_TYPE_VIEW, GTK_TYPE_DRAG_SOURCE);

	char observation[1024];
	if (dropTargets == 0 && dragSources == 0 && dragSourceInterface == NULL)
	{
		std::snprintf(observation, sizeof(observation),
			"the widget has %d attached controller(s), none of them a GtkDropTarget or a GtkDragSource; "
			"the widget class implements no GdkDragSource interface; the GTK4 port implements no "
			"GtkDropTarget / GtkDragDest at all (no 'drag' identifier in gtk4/*.cxx / gtk4/*.h), while the "
			"GTK3 backend did (gtk/ScintillaGTK.cxx:671 gtk_drag_dest_set)",
			dropTargets + dragSources);
		fail(8, "widget implements GTK4 drop-destination interface", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"GtkDropTarget controllers attached=%d, GtkDragSource controllers attached=%d, "
			"GdkDragSource interface implemented=%s",
			dropTargets, dragSources, dragSourceInterface ? "yes" : "no");
		pass(8, "widget implements GTK4 drop-destination interface", observation);
	}
}

static char g_clipboardText[512];
static int g_clipboardDone = 0;
static int g_clipboardStatus = 0;

static void onReadClipboardText(GObject* source, GAsyncResult* result, gpointer data)
{
	(void)data;
	GError* error = NULL;
	const char* text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), result, &error);
	if (text)
	{
		std::snprintf(g_clipboardText, sizeof(g_clipboardText), "%s", text);
		g_clipboardStatus = 1;
	}
	else
	{
		std::snprintf(g_clipboardText, sizeof(g_clipboardText), "%s",
			error ? error->message : "<no text>");
		g_clipboardStatus = -1;
		if (error)
			g_error_free(error);
	}
	g_clipboardDone = 1;
}

static void checkClipboard(Gate* gate)
{
	char observation[2048];

	const char* anchor = std::strstr(gate->text, "npp_probe_total");
	if (!anchor)
	{
		fail(9, "clipboard: SCI_COPY + selection round-trip + GdkClipboard round-trip",
			"selection anchor \"npp_probe_total\" not found in the document");
		return;
	}
	const long start = static_cast<long>(anchor - gate->text);
	const long end = start + static_cast<long>(std::strlen("npp_probe_total"));

	send(gate->view, SCI_SETSEL, static_cast<guintptr>(start), static_cast<gintptr>(end));
	send(gate->view, SCI_COPY, 0, 0);

	// The selection is read back through SCI_GETSELECTIONSTART / SCI_GETSELECTIONEND and
	// SCI_GETTEXTRANGE (Scintilla 4 and later dropped SCI_GETSELECTIONTEXT).
	const gintptr selectionStart = send(gate->view, SCI_GETSELECTIONSTART, 0, 0);
	const gintptr selectionEnd = send(gate->view, SCI_GETSELECTIONEND, 0, 0);

	char selection[256];
	std::memset(selection, 0, sizeof(selection));
	if (selectionEnd > selectionStart && (selectionEnd - selectionStart) < (gintptr)sizeof(selection) - 1)
		readRange(gate->view, static_cast<long>(selectionStart), static_cast<long>(selectionEnd),
			selection, sizeof(selection));

	// Now the GTK side: what did the backend put on the GdkClipboard?
	GdkClipboard* clipboard = gtk_widget_get_clipboard(GTK_WIDGET(gate->view));
	GdkContentFormats* formats = gdk_clipboard_get_formats(clipboard);
	gsize mimeCount = 0;
	const char* const* mimeTypes = gdk_content_formats_get_mime_types(formats, &mimeCount);
	gsize gtypeCount = 0;
	const GType* gtypes = gdk_content_formats_get_gtypes(formats, &gtypeCount);

	char mimeList[512];
	mimeList[0] = '\0';
	gsize i = 0;
	for (; i < mimeCount; ++i)
	{
		if (i)
			std::strncat(mimeList, ", ", sizeof(mimeList) - std::strlen(mimeList) - 1);
		std::strncat(mimeList, mimeTypes[i], sizeof(mimeList) - std::strlen(mimeList) - 1);
	}
	char gtypeList[512];
	gtypeList[0] = '\0';
	for (i = 0; i < gtypeCount; ++i)
	{
		if (i)
			std::strncat(gtypeList, ", ", sizeof(gtypeList) - std::strlen(gtypeList) - 1);
		std::strncat(gtypeList, g_type_name(gtypes[i]), sizeof(gtypeList) - std::strlen(gtypeList) - 1);
	}

	// Read the clipboard back as plain text - this is exactly what another application
	// would get from the "text/plain;charset=utf-8" target that the backend registers
	// (gtk4/ScintillaGTK.cxx:195).
	std::memset(g_clipboardText, 0, sizeof(g_clipboardText));
	g_clipboardDone = 0;
	g_clipboardStatus = 0;
	gdk_clipboard_read_text_async(clipboard, NULL, onReadClipboardText, NULL);

	int spins = 0;
	while (!g_clipboardDone && spins < 200)
	{
		g_main_context_iteration(NULL, FALSE);
		g_usleep(10000);
		++spins;
	}
	if (!g_clipboardDone)
		std::snprintf(g_clipboardText, sizeof(g_clipboardText), "<timeout after %d spins>", spins);

	const int scintillaOk = std::strcmp(selection, "npp_probe_total") == 0;
	const int gtkOk = g_clipboardStatus == 1 && std::strcmp(g_clipboardText, "npp_probe_total") == 0;

	if (scintillaOk && gtkOk)
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_SETSEL(%ld,%ld)+SCI_COPY, SCI_GETSELECTIONSTART=%lld SCI_GETSELECTIONEND=%lld, "
			"SCI_GETTEXTRANGE -> \"%s\"; GdkClipboard mime types=[%s] gtypes=[%s]; "
			"gdk_clipboard_read_text_async -> \"%s\"",
			start, end, static_cast<long long>(selectionStart), static_cast<long long>(selectionEnd),
			selection, mimeList, gtypeList, g_clipboardText);
		pass(9, "clipboard: SCI_COPY + selection round-trip + GdkClipboard round-trip", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"SCI_GETTEXTRANGE of the selection -> \"%s\" (start=%lld end=%lld); GdkClipboard mime types=[%s] "
			"gtypes=[%s]; gdk_clipboard_read_text_async -> \"%s\" (status %d)",
			selection, static_cast<long long>(selectionStart), static_cast<long long>(selectionEnd),
			mimeList, gtypeList, g_clipboardText, g_clipboardStatus);
		fail(9, "clipboard: SCI_COPY + selection round-trip + GdkClipboard round-trip", observation);
	}
}

// ---------------------------------------------------------------------------
// check 10: large file
// ---------------------------------------------------------------------------

static int makeBigFile(const char* path, long long targetBytes)
{
	const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
	{
		std::fprintf(stderr, "FAIL    cannot write %s\n", path);
		return 1;
	}

	// Every line is exactly 1024 bytes long, so the line count of the file is known.
	// The lines look like "int npp_probe_<n> = 0; /* xxx */" - the block comment is closed
	// on the same line, so the lexer does not stay in the comment state.
	const size_t lineBytes = 1024;
	const long long lines = targetBytes / static_cast<long long>(lineBytes);
	char* line = static_cast<char*>(std::malloc(lineBytes));
	if (!line)
	{
		::close(fd);
		return 1;
	}

	long long written = 0;
	long long i = 0;
	for (; i < lines; ++i)
	{
		char prefix[64];
		const int prefixLength = std::snprintf(prefix, sizeof(prefix), "int npp_probe_%lld = 0; /* ", i);
		std::memset(line, 'x', lineBytes);
		std::memcpy(line, prefix, static_cast<size_t>(prefixLength));
		std::memcpy(line + lineBytes - 4, " */\n", 4);
		if (::write(fd, line, lineBytes) != static_cast<ssize_t>(lineBytes))
		{
			std::fprintf(stderr, "FAIL    write error on %s\n", path);
			::close(fd);
			std::free(line);
			return 1;
		}
		written += static_cast<long long>(lineBytes);
	}

	// The very last line carries the probe keyword so that the style at the end of the
	// document is meaningful.
	std::memset(line, ' ', lineBytes);
	const char* probe = "return npp_probe_total;";
	std::memcpy(line, probe, std::strlen(probe));
	line[lineBytes - 1] = '\n';
	if (::write(fd, line, lineBytes) == static_cast<ssize_t>(lineBytes))
		written += static_cast<long long>(lineBytes);

	std::free(line);
	::close(fd);

	std::printf("INFO    wrote %s : %lld bytes, %lld lines\n", path, written, lines + 1);
	return 0;
}

static int runLargeFile(const char* path)
{
	const double programStart = nowSeconds();

	const int fd = ::open(path, O_RDONLY);
	if (fd < 0)
	{
		std::fprintf(stderr, "FAIL    10 cannot open %s\n", path);
		return 1;
	}
	struct stat info;
	if (::fstat(fd, &info) != 0)
	{
		::close(fd);
		std::fprintf(stderr, "FAIL    10 cannot stat %s\n", path);
		return 1;
	}
	const long long fileSize = static_cast<long long>(info.st_size);

	ScintillaView* view = SCINTILLA_VIEW(scintilla_view_new());
	if (!view)
	{
		::close(fd);
		std::fprintf(stderr, "FAIL    10 scintilla_view_new() returned null\n");
		return 1;
	}

	// Load the file in chunks with SCI_APPENDTEXT so that the test does not need a
	// second full-size copy of the document in the process.  Since Scintilla 4,
	// SCI_ADDTEXT/SCI_APPENDTEXT take the number of characters in wParam and a NUL
	// terminated string in lParam.
	const double loadStart = nowSeconds();
	const size_t chunkBytes = 4u * 1024u * 1024u;
	char* chunk = static_cast<char*>(std::malloc(chunkBytes + 1));
	if (!chunk)
	{
		::close(fd);
		return 1;
	}

	long long loaded = 0;
	int ioError = 0;
	for (;;)
	{
		const ssize_t got = ::read(fd, chunk, chunkBytes);
		if (got < 0)
		{
			ioError = 1;
			break;
		}
		if (got == 0)
			break;
		chunk[got] = '\0';
		send(view, SCI_APPENDTEXT, static_cast<guintptr>(got), reinterpret_cast<gintptr>(chunk));
		loaded += static_cast<long long>(got);
	}
	::close(fd);
	std::free(chunk);
	const double loadSeconds = nowSeconds() - loadStart;

	const gintptr documentLength = send(view, SCI_GETLENGTH, 0, 0);
	const gintptr lineCount = send(view, SCI_GETLINECOUNT, 0, 0);

	// Jump to the last line.
	const double jumpStart = nowSeconds();
	const gintptr lastLine = lineCount > 0 ? lineCount - 1 : 0;
	send(view, SCI_GOTOLINE, static_cast<guintptr>(lastLine), 0);
	const gintptr currentPos = send(view, SCI_GETCURRENTPOS, 0, 0);
	const gintptr currentLine = send(view, SCI_LINEFROMPOSITION, static_cast<guintptr>(currentPos), 0);
	const double jumpSeconds = nowSeconds() - jumpStart;

	// Style at the end of the document, without a lexer.
	const gintptr endPosition = documentLength > 0 ? documentLength - 1 : 0;
	const gintptr styleWithoutLexer = send(view, SCI_GETSTYLEAT, static_cast<guintptr>(endPosition), 0);

	// Now install the Lexilla cpp lexer and colourise the tail of the document, so that
	// the style at the end is a real lexer style and not the default style 0.
	gintptr styleAtKeyword = -1;
	long long keywordPosition = -1;
	ILexer5* lexer = CreateLexer("cpp");
	if (lexer)
	{
		scintilla_view_set_lexer(view, lexer);

		KeywordList keywords[MAX_KEYWORD_LISTS];
		char errorText[256];
		const int keywordCount = loadKeywordLists(NPP_LANGS_XML, "cpp", keywords, MAX_KEYWORD_LISTS,
			errorText, sizeof(errorText));
		static const char* const classes[3] = { "instre1", "type1", "instre2" };
		static const int wordLists[3] = { 0, 1, 3 };
		int i = 0;
		for (; i < keywordCount; ++i)
		{
			int m = 0;
			for (; m < 3; ++m)
			{
				if (std::strcmp(keywords[i].name, classes[m]) == 0 && keywords[i].text[0] != '\0')
				{
					send(view, SCI_SETKEYWORDS, static_cast<guintptr>(wordLists[m]),
						reinterpret_cast<gintptr>(keywords[i].text));
					break;
				}
			}
			std::free(keywords[i].text);
		}

		const gintptr tailStart = documentLength > 8192 ? documentLength - 8192 : 0;
		send(view, SCI_COLOURISE, static_cast<guintptr>(tailStart), -1);

		const gintptr tailLength = documentLength - tailStart;
		char* tail = static_cast<char*>(std::malloc(static_cast<size_t>(tailLength) + 1));
		if (tail)
		{
			readRange(view, static_cast<long>(tailStart), static_cast<long>(documentLength),
				tail, static_cast<size_t>(tailLength) + 1);
			const char* at = std::strstr(tail, "return npp_probe_total");
			if (at)
			{
				keywordPosition = tailStart + static_cast<long long>(at - tail);
				styleAtKeyword = send(view, SCI_GETSTYLEAT, static_cast<guintptr>(keywordPosition), 0);
			}
			std::free(tail);
		}
	}

	const double totalSeconds = nowSeconds() - programStart;
	const long rssKb = peakRssKb();

	std::printf("INFO    file=%s size=%lld bytes, loaded=%lld bytes, SCI_GETLENGTH=%lld, SCI_GETLINECOUNT=%lld\n",
		path, fileSize, loaded, static_cast<long long>(documentLength), static_cast<long long>(lineCount));
	std::printf("INFO    load wall time=%.2f s, jump-to-last-line=%.3f s, total=%.2f s, peak RSS=%ld kB (%.0f MiB)\n",
		loadSeconds, jumpSeconds, totalSeconds, rssKb, static_cast<double>(rssKb) / 1024.0);

	char observation[1024];
	if (ioError)
	{
		std::snprintf(observation, sizeof(observation), "I/O error while reading %s", path);
		fail(10, "~1 GB file loads, last line reachable, style at the end", observation);
		return 1;
	}

	const int lengthOk = documentLength == static_cast<gintptr>(fileSize);
	const int lineOk = currentLine == lastLine;
	const int styleOk = styleAtKeyword == SCE_C_WORD;

	if (lengthOk && lineOk && styleOk)
	{
		std::snprintf(observation, sizeof(observation),
			"loaded %lld bytes in %.2f s, SCI_GETLENGTH=%lld == file size %lld, SCI_GOTOLINE(%lld) -> "
			"SCI_GETCURRENTPOS=%lld SCI_LINEFROMPOSITION=%lld, SCI_GETSTYLEAT(end)=%lld, "
			"SCI_GETSTYLEAT(\"return\"@%lld)=%lld (SCE_C_WORD=%d), wall=%.2f s, peak RSS=%ld kB (%.0f MiB)",
			loaded, loadSeconds, static_cast<long long>(documentLength), fileSize,
			static_cast<long long>(lastLine), static_cast<long long>(currentPos),
			static_cast<long long>(currentLine), static_cast<long long>(styleWithoutLexer),
			keywordPosition, static_cast<long long>(styleAtKeyword), SCE_C_WORD,
			totalSeconds, rssKb, static_cast<double>(rssKb) / 1024.0);
		pass(10, "~1 GB file loads, last line reachable, style at the end", observation);
	}
	else
	{
		std::snprintf(observation, sizeof(observation),
			"loaded=%lld bytes, SCI_GETLENGTH=%lld vs file size %lld, SCI_LINEFROMPOSITION=%lld (expected %lld), "
			"SCI_GETSTYLEAT(\"return\")=%lld (expected SCE_C_WORD=%d), wall=%.2f s, peak RSS=%ld kB",
			loaded, static_cast<long long>(documentLength), fileSize,
			static_cast<long long>(currentLine), static_cast<long long>(lastLine),
			static_cast<long long>(styleAtKeyword), SCE_C_WORD, totalSeconds, rssKb);
		fail(10, "~1 GB file loads, last line reachable, style at the end", observation);
	}
	return g_failures == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// application
// ---------------------------------------------------------------------------

struct AppContext
{
	Gate gate;
	StyleSheet sheet;
	KeywordList keywords[MAX_KEYWORD_LISTS];
	int keywordCount;
	int waited;
};

static gboolean onWaitForMap(gpointer data)
{
	AppContext* context = static_cast<AppContext*>(data);
	if (!context->gate.view)
		return G_SOURCE_REMOVE;
	if (gtk_widget_get_mapped(GTK_WIDGET(context->gate.view)) ||
		gtk_widget_get_realized(GTK_WIDGET(context->gate.view)))
		return G_SOURCE_REMOVE;
	return G_SOURCE_CONTINUE;
}

static void runChecks(AppContext* context)
{
	GtkWidget* widget = GTK_WIDGET(context->gate.view);

	std::printf("INFO    widget type=%s, realized=%d, mapped=%d, visible=%d, can-focus=%d\n",
		g_type_name(G_OBJECT_TYPE(widget)),
		gtk_widget_get_realized(widget) ? 1 : 0,
		gtk_widget_get_mapped(widget) ? 1 : 0,
		gtk_widget_get_visible(widget) ? 1 : 0,
		gtk_widget_get_can_focus(widget) ? 1 : 0);

	checkWidgetAndText(&context->gate);
	checkLexing(&context->gate, context->keywords, context->keywordCount);
	checkMarginsAndMarkers(&context->gate);
	checkAnnotations(&context->gate);
	checkColoursFromNotepadPlusPlus(&context->gate, &context->sheet);
	checkInputMethod(&context->gate);
	checkAccessibility(&context->gate);
	checkDragAndDrop(&context->gate);
	checkClipboard(&context->gate);

	char summary[128];
	std::snprintf(summary, sizeof(summary), "%s",
		g_failures == 0 ? "no failure(s)" : "one or more failure(s)");
	report(g_failures == 0 ? "PASS" : "FAIL", 0, summary, g_failures == 0 ? "all checks passed" : "see the lines above");
}

static void onActivate(GtkApplication* application, gpointer userData)
{
	AppContext* context = static_cast<AppContext*>(userData);

	GtkWidget* window = gtk_application_window_new(application);
	gtk_window_set_title(GTK_WINDOW(window), "Notepad++ GTK4 gate - Scintilla GTK4 backend");
	gtk_window_set_default_size(GTK_WINDOW(window), 900, 700);

	GtkWidget* view = scintilla_view_new();
	context->gate.view = SCINTILLA_VIEW(view);
	context->gate.window = window;

	gtk_window_set_child(GTK_WINDOW(window), view);
	gtk_window_present(GTK_WINDOW(window));

	// Wait until the widget really is realized/mapped before asserting anything.
	g_timeout_add(50, onWaitForMap, context);
}

static gboolean onRunChecks(gpointer data)
{
	AppContext* context = static_cast<AppContext*>(data);
	if (!context->gate.view)
	{
		g_application_quit(G_APPLICATION(g_application_get_default()));
		return G_SOURCE_REMOVE;
	}
	const int mapped = gtk_widget_get_mapped(GTK_WIDGET(context->gate.view)) ||
		gtk_widget_get_realized(GTK_WIDGET(context->gate.view));
	if (!mapped)
	{
		context->waited += 250;
		if (context->waited < 5000)
			return G_SOURCE_CONTINUE;
	}

	runChecks(context);
	g_application_quit(G_APPLICATION(g_application_get_default()));
	return G_SOURCE_REMOVE;
}

static int runChecksApplication()
{
	AppContext context;
	std::memset(&context, 0, sizeof(context));

	char errorText[512];
	if (loadStyleSheet(NPP_STYLERS_XML, &context.sheet, errorText, sizeof(errorText)) != 0)
	{
		std::fprintf(stderr, "FAIL    cannot load %s: %s\n", NPP_STYLERS_XML, errorText);
		return 1;
	}
	std::printf("INFO    loaded %s: %d GlobalStyles, %d lexer sets\n", NPP_STYLERS_XML,
		context.sheet.globalCount, context.sheet.lexerCount);

	context.keywordCount = loadKeywordLists(NPP_LANGS_XML, "cpp", context.keywords, MAX_KEYWORD_LISTS,
		errorText, sizeof(errorText));
	if (context.keywordCount == 0)
		std::fprintf(stderr, "INFO    no keyword lists: %s\n", errorText);
	else
		std::printf("INFO    loaded %d keyword list(s) for \"cpp\" from %s\n", context.keywordCount, NPP_LANGS_XML);

	GtkApplication* application = gtk_application_new("org.notepadplusplus.gtk4gate", G_APPLICATION_NON_UNIQUE);
	g_signal_connect(application, "activate", G_CALLBACK(onActivate), &context);

	// A GLib timeout performs the assertions once the widget is mapped, then quits.
	g_timeout_add(250, onRunChecks, &context);

	char* argv[] = { const_cast<char*>("gtk4_gate"), NULL };
	const int status = g_application_run(G_APPLICATION(application), 1, argv);
	g_object_unref(application);

	int i = 0;
	for (; i < context.keywordCount; ++i)
		std::free(context.keywords[i].text);

	return status == 0 && g_failures == 0 ? 0 : 1;
}

static void printUsage(const char* program)
{
	std::printf("usage: %s --checks | --large-file <path> | --make-big-file <path> <bytes>\n", program);
}

int main(int argc, char** argv)
{
	const char* mode = NULL;
	const char* path = NULL;
	long long bytes = 0;

	int i = 1;
	for (; i < argc; ++i)
	{
		const char* argument = argv[i];
		if (std::strcmp(argument, "--checks") == 0)
			mode = "checks";
		else if (std::strcmp(argument, "--large-file") == 0 && i + 1 < argc)
		{
			mode = "large-file";
			path = argv[++i];
		}
		else if (std::strcmp(argument, "--make-big-file") == 0 && i + 2 < argc)
		{
			mode = "make-big-file";
			path = argv[++i];
			bytes = std::atoll(argv[++i]);
		}
		else if (std::strcmp(argument, "--help") == 0 || std::strcmp(argument, "-h") == 0)
		{
			printUsage(argv[0]);
			return 0;
		}
		else
		{
			printUsage(argv[0]);
			return 2;
		}
	}

	if (mode && std::strcmp(mode, "make-big-file") == 0)
		return makeBigFile(path, bytes);

	if (mode && std::strcmp(mode, "large-file") == 0)
	{
		if (!gtk_init_check())
		{
			std::fprintf(stderr, "FAIL    10 gtk_init_check() failed: no display available\n");
			return 2;
		}
		return runLargeFile(path);
	}

	if (!mode || std::strcmp(mode, "checks") != 0)
	{
		printUsage(argv[0]);
		return 2;
	}

	if (!gtk_init_check())
	{
		std::fprintf(stderr, "FAIL    gtk_init_check() failed: no display available\n");
		return 2;
	}
	return runChecksApplication();
}
