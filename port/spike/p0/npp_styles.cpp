// P0 spike: Notepad++ styling pipeline on top of the vendored Scintilla GTK backend.
//
// The parsing mirrors Notepad++'s own handling of the styles XML:
//   - colours:      PowerEditor/src/Parameters.cpp:5497-5508 (hexStrVal + RGB() layout)
//   - font flags:   PowerEditor/src/MISC/Common/NppConstants.h:305-310 (FONTSTYLE_*)
//   - application:  PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:869-898
//                   (setSpecialStyle -> SCI_STYLESETFORE/BACK/BOLD/ITALIC/UNDERLINE/FONT/SIZE)

#include "npp_styles.h"

#include <cstdlib>

#include "pugixml.hpp"
#include "Scintilla.h"

namespace npp_styles {

namespace {

// Mirror of Notepad++'s strVal()/hexStrVal().
// PowerEditor/src/Parameters.cpp:658-676
int hexStrVal(const char* str)
{
	if (!str)
		return -1;
	if (!str[0])
		return 0;

	char* finStr = nullptr;
	const int result = static_cast<int>(std::strtol(str, &finStr, 16));
	if (*finStr != '\0')
		return -1;
	return result;
}

// Mirror of Notepad++'s colour computation for fgColor/bgColor.
// PowerEditor/src/Parameters.cpp:5497-5508
// Windows COLORREF (and Scintilla's IP RGB) layout is 0x00BBGGRR, so:
//   red   -> bits 0-7, green -> bits 8-15, blue -> bits 16-23
int colorFromHex(const char* hex)
{
	const int result = hexStrVal(hex);
	const int red = (result >> 16) & 0xFF;
	const int green = (result >> 8) & 0xFF;
	const int blue = result & 0xFF;
	return (red | (green << 8) | (blue << 16)) | (result & 0xFF000000);
}

// Parses one <WidgetStyle> or <WordsStyle> element.
Style parseStyle(const pugi::xml_node& node)
{
	Style style;
	style.name = node.attribute("name").as_string("");

	// styleID: as_int() on a missing attribute yields the default, on an empty value
	// pugixml yields INT_MIN; both are rejected below as "no style".
	style.styleID = node.attribute("styleID").as_int(STYLE_NOT_USED);
	if (style.styleID < 0)
		style.styleID = STYLE_NOT_USED;

	const pugi::xml_attribute fg = node.attribute("fgColor");
	if (!fg.empty())
	{
		style.fgColor = colorFromHex(fg.value());
		style.hasForeground = true;
	}

	const pugi::xml_attribute bg = node.attribute("bgColor");
	if (!bg.empty())
	{
		style.bgColor = colorFromHex(bg.value());
		style.hasBackground = true;
	}

	// colorStyle is optional; Notepad++ defaults to COLORSTYLE_ALL.
	// PowerEditor/src/Parameters.cpp:5511
	style.colorStyle = node.attribute("colorStyle").as_int(COLORSTYLE_ALL);

	const pugi::xml_attribute fontName = node.attribute("fontName");
	if (!fontName.empty())
		style.fontName = fontName.value();

	// fontStyle is Notepad++'s bitmask: 1=bold, 2=italic, 4=underline.
	// PowerEditor/src/MISC/Common/NppConstants.h:305-310
	style.fontStyle = node.attribute("fontStyle").as_int(STYLE_NOT_USED);
	style.fontSize = node.attribute("fontSize").as_int(STYLE_NOT_USED);

	return style;
}

// Mirrors Notepad++'s ScintillaEditView::setSpecialStyle().
// PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:869-898
void applyStyle(const Style& style, const SendMessage& send)
{
	const unsigned long id = static_cast<unsigned long>(style.styleID);

	if (style.colorStyle & COLORSTYLE_FOREGROUND)
		send(SCI_STYLESETFORE, id, style.fgColor);

	if (style.colorStyle & COLORSTYLE_BACKGROUND)
		send(SCI_STYLESETBACK, id, style.bgColor);

	if (!style.fontName.empty())
		send(SCI_STYLESETFONT, id, static_cast<long long>(reinterpret_cast<intptr_t>(style.fontName.c_str())));

	if (style.fontStyle != STYLE_NOT_USED)
	{
		send(SCI_STYLESETBOLD, id, style.fontStyle & FONTSTYLE_BOLD);
		send(SCI_STYLESETITALIC, id, style.fontStyle & FONTSTYLE_ITALIC);
		send(SCI_STYLESETUNDERLINE, id, style.fontStyle & FONTSTYLE_UNDERLINE);
	}

	if (style.fontSize > 0)
		send(SCI_STYLESETSIZE, id, style.fontSize);
}

}  // namespace

bool StyleSheet::load(const std::string& xmlPath, std::string& error)
{
	_widgetStyles.clear();
	_lexers.clear();

	pugi::xml_document doc;
	const pugi::xml_parse_result result = doc.load_file(xmlPath.c_str(), pugi::parse_default | pugi::parse_comments | pugi::parse_declaration);
	if (!result)
	{
		error = xmlPath + ": " + result.description();
		return false;
	}

	const pugi::xml_node root = doc.child("NotepadPlus");
	if (!root)
	{
		error = xmlPath + ": <NotepadPlus> root element not found";
		return false;
	}

	const pugi::xml_node globalStyles = root.child("GlobalStyles");
	for (pugi::xml_node node = globalStyles.child("WidgetStyle"); node; node = node.next_sibling("WidgetStyle"))
	{
		const Style style = parseStyle(node);
		if (style.styleID == STYLE_NOT_USED)
			continue;
		_widgetStyles.push_back(style);
	}

	const pugi::xml_node lexerStyles = root.child("LexerStyles");
	for (pugi::xml_node lexerNode = lexerStyles.child("LexerType"); lexerNode; lexerNode = lexerNode.next_sibling("LexerType"))
	{
		LexerStyles set;
		set.name = lexerNode.attribute("name").as_string("");
		if (set.name.empty())
			continue;

		for (pugi::xml_node node = lexerNode.child("WordsStyle"); node; node = node.next_sibling("WordsStyle"))
		{
			const Style style = parseStyle(node);
			if (style.styleID == STYLE_NOT_USED)
				continue;
			set.wordsStyles.push_back(style);
		}
		_lexers.push_back(set);
	}

	if (_widgetStyles.empty() && _lexers.empty())
	{
		error = xmlPath + ": no <GlobalStyles> or <LexerStyles> entries found";
		return false;
	}
	return true;
}

const Style* StyleSheet::widgetStyle(int styleID) const
{
	for (const Style& style : _widgetStyles)
	{
		if (style.styleID == styleID)
			return &style;
	}
	return nullptr;
}

const LexerStyles* StyleSheet::lexer(const std::string& lexerName) const
{
	for (const LexerStyles& set : _lexers)
	{
		if (set.name == lexerName)
			return &set;
	}
	return nullptr;
}

const Style* StyleSheet::lexerStyle(const std::string& lexerName, int styleID) const
{
	const LexerStyles* set = lexer(lexerName);
	if (!set)
		return nullptr;
	for (const Style& style : set->wordsStyles)
	{
		if (style.styleID == styleID)
			return &style;
	}
	return nullptr;
}

int applyGlobalStyles(const StyleSheet& sheet, const SendMessage& send)
{
	int applied = 0;
	for (const Style& style : sheet.widgetStyles())
	{
		if (style.styleID < STYLE_DEFAULT || style.styleID > STYLE_LASTPREDEFINED)
			continue;  // Notepad++ applies those to dedicated features, not to a STYLE_* id
		applyStyle(style, send);
		++applied;
	}
	return applied;
}

int applyLexerStyles(const StyleSheet& sheet, const std::string& lexerName, const SendMessage& send)
{
	const LexerStyles* set = sheet.lexer(lexerName);
	if (!set)
		return 0;

	for (const Style& style : set->wordsStyles)
	{
		applyStyle(style, send);
	}
	return static_cast<int>(set->wordsStyles.size());
}

bool loadKeywordLists(const std::string& xmlPath, const std::string& language, KeywordLists& lists, std::string& error)
{
	lists.clear();

	pugi::xml_document doc;
	const pugi::xml_parse_result result = doc.load_file(xmlPath.c_str(), pugi::parse_default | pugi::parse_comments | pugi::parse_declaration);
	if (!result)
	{
		error = xmlPath + ": " + result.description();
		return false;
	}

	const pugi::xml_node root = doc.child("NotepadPlus");
	if (!root)
	{
		error = xmlPath + ": <NotepadPlus> root element not found";
		return false;
	}

	pugi::xml_node languageNode;
	for (pugi::xml_node node = root.child("Languages").child("Language"); node; node = node.next_sibling("Language"))
	{
		if (std::string(node.attribute("name").as_string("")) == language)
		{
			languageNode = node;
			break;
		}
	}
	if (!languageNode)
	{
		error = xmlPath + ": no <Language name=\"" + language + "\">";
		return false;
	}

	for (pugi::xml_node node = languageNode.child("Keywords"); node; node = node.next_sibling("Keywords"))
	{
		const std::string name = node.attribute("name").as_string("");
		if (name.empty())
			continue;
		lists.emplace_back(name, node.text().as_string(""));
	}

	if (lists.empty())
	{
		error = xmlPath + ": <Language name=\"" + language + "\"> has no <Keywords>";
		return false;
	}
	return true;
}

int applyKeywords(const KeywordLists& lists, const SendMessage& send)
{
	// Notepad++'s mapping for the C/C++ family.
	// PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:1270-1276
	//   SCI_SETKEYWORDS 0 <- instruction words  -> SCE_C_WORD      (5)
	//   SCI_SETKEYWORDS 1 <- type words        -> SCE_C_WORD2     (16)
	//   SCI_SETKEYWORDS 3 <- global classes    -> SCE_C_GLOBALCLASS(19)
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
	for (const Mapping& entry : mapping)
	{
		for (const auto& list : lists)
		{
			if (list.first == entry.keywordClass && !list.second.empty())
			{
				send(SCI_SETKEYWORDS, static_cast<unsigned long>(entry.wordList), static_cast<long long>(reinterpret_cast<intptr_t>(list.second.c_str())));
				++applied;
			}
		}
	}
	return applied;
}

}  // namespace npp_styles
