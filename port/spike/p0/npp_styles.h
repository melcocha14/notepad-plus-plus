#ifndef NPP_STYLES_H
#define NPP_STYLES_H

// P0 spike: Notepad++ styling pipeline on top of the vendored Scintilla GTK backend.
//
// Parses a Notepad++ styles XML (PowerEditor/src/stylers.model.xml, or a user stylers.xml)
// with the vendored pugixml and applies the result to a Scintilla widget through
// Notepad++-style message calls (SCI_STYLESET*).
//
// Colour convention: Notepad++ stores colours as Windows COLORREF (0x00BBGGRR).
// Scintilla's SCI_STYLESETFORE / SCI_STYLEGETFORE use the very same "IP RGB" layout
// (scintilla/src/Geometry.h:184-213: rgbMask, gShift=8, bShift=16, ColourRGBA::FromIpRGB),
// so the parsed value is handed to Scintilla unchanged.

#include <functional>
#include <string>
#include <vector>

#include "Scintilla.h"  // STYLE_DEFAULT..STYLE_LASTPREDEFINED, SCI_STYLESET*

namespace npp_styles {

// Mirror of Notepad++'s FontStyle enum.
// PowerEditor/src/MISC/Common/NppConstants.h:305-310
inline constexpr int FONTSTYLE_NONE = 0;
inline constexpr int FONTSTYLE_BOLD = 1;       // bit 0
inline constexpr int FONTSTYLE_ITALIC = 2;     // bit 1
inline constexpr int FONTSTYLE_UNDERLINE = 4;  // bit 2

// Mirror of Notepad++'s STYLE_NOT_USED.
// PowerEditor/src/MISC/Common/NppConstants.h:312
inline constexpr int STYLE_NOT_USED = -1;

// Mirror of Notepad++'s COLORSTYLE_* flags.
// PowerEditor/src/MISC/Common/NppConstants.h:314-316
inline constexpr int COLORSTYLE_FOREGROUND = 0x01;
inline constexpr int COLORSTYLE_BACKGROUND = 0x02;
inline constexpr int COLORSTYLE_ALL = COLORSTYLE_FOREGROUND | COLORSTYLE_BACKGROUND;

struct Style
{
	std::string name{};
	int styleID = STYLE_NOT_USED;
	int fgColor = STYLE_NOT_USED;   // COLORREF / IP RGB (0x00BBGGRR)
	int bgColor = STYLE_NOT_USED;
	int colorStyle = COLORSTYLE_ALL;
	std::string fontName{};
	int fontStyle = STYLE_NOT_USED; // Notepad++ bitmask, see FONTSTYLE_* above
	int fontSize = STYLE_NOT_USED;
	bool hasForeground = false;     // the XML carried a fgColor attribute
	bool hasBackground = false;     // the XML carried a bgColor attribute
};

struct LexerStyles
{
	std::string name{};             // <LexerType name="...">
	std::vector<Style> wordsStyles{};
};

// Notepad++-style message call: (message, wParam, lParam).
// lParam carries pointers for the messages that take strings.
using SendMessage = std::function<long long(unsigned int message, unsigned long wParam, long long lParam)>;

// Keyword lists of one language, as Notepad++ keeps them in langs.model.xml.
// The key is Notepad++'s keyword class name ("instre1", "type1", ...).
using KeywordLists = std::vector<std::pair<std::string, std::string>>;

// Parses the <Keywords> entries of one <Language> of a Notepad++ langs XML
// (PowerEditor/src/langs.model.xml). Returns false and fills error on failure.
bool loadKeywordLists(const std::string& xmlPath, const std::string& language, KeywordLists& lists, std::string& error);

class StyleSheet
{
public:
	// Parses a Notepad++ styles XML. Returns false and fills error on failure.
	bool load(const std::string& xmlPath, std::string& error);

	const Style* widgetStyle(int styleID) const;
	const Style* lexerStyle(const std::string& lexerName, int styleID) const;
	const LexerStyles* lexer(const std::string& lexerName) const;

	const std::vector<Style>& widgetStyles() const { return _widgetStyles; }
	const std::vector<LexerStyles>& lexers() const { return _lexers; }

private:
	std::vector<Style> _widgetStyles{};
	std::vector<LexerStyles> _lexers{};
};

// Applies the <GlobalStyles>/<WidgetStyle> entries whose styleID is one of the predefined
// Scintilla styles (STYLE_DEFAULT..STYLE_LASTPREDEFINED). Returns the number of styles applied.
int applyGlobalStyles(const StyleSheet& sheet, const SendMessage& send);

// Applies the <LexerStyles>/<LexerType name="...">/<WordsStyle> entries of one lexer.
// Returns the number of styles applied.
int applyLexerStyles(const StyleSheet& sheet, const std::string& lexerName, const SendMessage& send);

// Sends keyword lists to the lexer with SCI_SETKEYWORDS, using Notepad++'s mapping for the
// C/C++ family: word list 0 = instruction words (SCE_C_WORD), word list 1 = type words
// (SCE_C_WORD2), word list 3 = global classes (SCE_C_GLOBALCLASS).
// Returns the number of keyword lists sent.
int applyKeywords(const KeywordLists& lists, const SendMessage& send);

}  // namespace npp_styles

#endif  // NPP_STYLES_H
