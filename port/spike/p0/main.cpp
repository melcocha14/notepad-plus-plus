// P0 feasibility spike for the native Linux port of Notepad++.
//
//   * vendored Scintilla 5.7.0 GTK backend (scintilla/gtk) provides the editor widget
//   * vendored Lexilla 5.6.0 (lexilla/src) is loaded at runtime through CreateLexer()
//   * Notepad++'s own styling pipeline: stylers.model.xml is parsed with the vendored
//     pugixml and applied with Notepad++-style SCI_STYLESET* message calls
//
// Usage:
//   npp_spike [--self-test] [--styles <stylers.xml>] [--lexer <name>] [file]
//
//   --self-test   run the P0 assertions without mapping a window
//   --styles      Notepad++ styles XML (default: the build-time path of
//                 PowerEditor/src/stylers.model.xml)
//   --lexer       Lexilla lexer name (default: "cpp")

#include <gtk/gtk.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include <unistd.h>

#include "ScintillaTypes.h"
#include "Scintilla.h"

using namespace Scintilla;  // uptr_t/sptr_t are used unqualified by ScintillaWidget.h

#include "ScintillaWidget.h"

#include "ILexer.h"
#include "Lexilla.h"
#include "SciLexer.h"

#include "npp_styles.h"

#ifndef NPP_STYLERS_XML
#define NPP_STYLERS_XML "../../../PowerEditor/src/stylers.model.xml"
#endif

#ifndef NPP_LANGS_XML
#define NPP_LANGS_XML "../../../PowerEditor/src/langs.model.xml"
#endif

namespace {

// The keyword used by the self-test to prove that lexing really ran.
const char* const PROBE_TOKEN = "return npp_probe_total";

struct Options
{
	bool selfTest = false;
	std::string file;
	std::string stylesPath = NPP_STYLERS_XML;
	std::string lexerName = "cpp";
};

long long send(ScintillaObject* sci, unsigned int message, unsigned long wParam, long long lParam)
{
	return static_cast<long long>(scintilla_object_send_message(sci, message, static_cast<guintptr>(wParam), static_cast<gintptr>(lParam)));
}

std::string hex(long long value)
{
	char buffer[32];
	std::snprintf(buffer, sizeof(buffer), "0x%08llX", static_cast<unsigned long long>(value));
	return buffer;
}

std::string readFile(const std::string& path, bool& ok)
{
	std::ifstream input(path, std::ios::binary);
	if (!input)
	{
		ok = false;
		return {};
	}
	std::ostringstream content;
	content << input.rdbuf();
	ok = true;
	return content.str();
}

std::string executableDir()
{
	char buffer[4096];
	const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
	if (length <= 0)
		return {};
	buffer[length] = '\0';
	const std::string path(buffer);
	const size_t slash = path.find_last_of('/');
	if (slash == std::string::npos)
		return {};
	return path.substr(0, slash);
}

std::string findSampleFile(bool& ok)
{
	const std::string directory = executableDir();
	if (!directory.empty())
	{
		const std::string candidate = directory + "/sample.cpp";
		bool readable = false;
		readFile(candidate, readable);
		if (readable)
		{
			ok = true;
			return candidate;
		}
	}
	ok = false;
	return "sample.cpp";
}

struct Editor
{
	ScintillaObject* sci = nullptr;
	int failedAssertion = 0;  // number of the self-test assertion that could not be set up
	std::string error;
};

// Creates the Scintilla widget, loads the Lexilla lexer, fills the document and applies
// Notepad++'s styles.
Editor createEditor(const std::string& text, const std::string& stylesPath, const std::string& lexerName, npp_styles::StyleSheet& sheet)
{
	Editor editor;

	// The GTK backend registers "ScintillaObject" as a GtkContainer subclass and installs
	// no GObject properties (scintilla/gtk/ScintillaGTK.cxx:3199-3233), so the widget is
	// created with g_object_new() and an empty property list - exactly as Scintilla does
	// internally (scintilla/gtk/ScintillaGTK.cxx:3335).
	editor.sci = SCINTILLA_OBJECT(g_object_new(SCINTILLA_TYPE_OBJECT, nullptr));
	if (!editor.sci)
	{
		editor.failedAssertion = 1;
		editor.error = "g_object_new(SCINTILLA_TYPE_OBJECT) returned null";
		return editor;
	}

	// Lexilla lexer loaded at run time; this is the path Notepad++ uses through NPPM_CREATELEXER.
	ILexer5* lexer = CreateLexer(lexerName.c_str());
	if (!lexer)
	{
		editor.failedAssertion = 2;
		editor.error = "CreateLexer(\"" + lexerName + "\") returned null";
		return editor;
	}
	// From here on Scintilla owns the lexer and releases it with ILexer5::Release()
	// (scintilla/src/Document.h:243-256), so it must not be deleted here.
	send(editor.sci, SCI_SETILEXER, 0, static_cast<long long>(reinterpret_cast<intptr_t>(lexer)));

	ScintillaObject* sci = editor.sci;
	const npp_styles::SendMessage sender = [sci](unsigned int message, unsigned long wParam, long long lParam) {
		return send(sci, message, wParam, lParam);
	};

	// The Lexilla C++ lexer has NO built-in keyword list: the host has to hand the keywords
	// over with SCI_SETKEYWORDS. Notepad++ does that from its own langs.model.xml
	// (PowerEditor/src/ScintillaComponent/ScintillaEditView.cpp:1270-1276).
	npp_styles::KeywordLists keywords;
	std::string keywordError;
	if (npp_styles::loadKeywordLists(NPP_LANGS_XML, lexerName, keywords, keywordError))
	{
		const int keywordLists = npp_styles::applyKeywords(keywords, sender);
		std::printf("INFO  applied %d keyword list(s) from %s\n", keywordLists, NPP_LANGS_XML);
	}
	else
	{
		std::printf("INFO  no keyword lists applied: %s\n", keywordError.c_str());
	}

	send(editor.sci, SCI_SETTEXT, 0, static_cast<long long>(reinterpret_cast<intptr_t>(text.c_str())));

	// Run the lexer now: the GTK backend would otherwise colour the text in its idle handler.
	send(editor.sci, SCI_COLOURISE, 0, -1);

	std::string error;
	if (!sheet.load(stylesPath, error))
	{
		editor.failedAssertion = 4;
		editor.error = "styles: " + error;
		return editor;
	}

	const int globalStyles = npp_styles::applyGlobalStyles(sheet, sender);
	const int lexerStyles = npp_styles::applyLexerStyles(sheet, lexerName, sender);
	std::printf("INFO  applied %d global styles and %d lexer styles from %s\n", globalStyles, lexerStyles, stylesPath.c_str());

	return editor;
}

int runSelfTest(const Options& options)
{
	bool readable = false;
	std::string samplePath = findSampleFile(readable);
	std::string text = readFile(samplePath, readable);
	if (!readable)
	{
		std::fprintf(stderr, "FAIL  1 sample.cpp cannot be read\n");
		return 1;
	}

	int failures = 0;
	const auto check = [&failures](bool condition, const std::string& label, const std::string& detail) {
		std::printf("%s  %s - %s\n", condition ? "PASS" : "FAIL", label.c_str(), detail.c_str());
		if (!condition)
			++failures;
	};

	npp_styles::StyleSheet sheet;
	Editor editor = createEditor(text, options.stylesPath, options.lexerName, sheet);
	if (!editor.sci)
	{
		std::printf("FAIL  %d  %s\n", editor.failedAssertion, editor.error.c_str());
		return 1;
	}
	ScintillaObject* sci = editor.sci;

	// 1 - widget constructed and holds the file
	const long long length = send(sci, SCI_GETLENGTH, 0, 0);
	check(length == static_cast<long long>(text.size()),
		"1 widget constructed, SCI_GETLENGTH equals the byte length of sample.cpp",
		"SCI_GETLENGTH=" + std::to_string(length) + ", byte length of " + samplePath + "=" + std::to_string(text.size()));

	// 2 - Lexilla lexer loaded and installed
	const long long lexerId = send(sci, SCI_GETLEXER, 0, 0);
	check(lexerId == SCLEX_CPP,
		"2 CreateLexer(\"cpp\") non-null, SCI_GETLEXER == SCLEX_CPP",
		"SCI_GETLEXER=" + std::to_string(lexerId) + ", SCLEX_CPP=" + std::to_string(SCLEX_CPP));

	// 3 - lexing really ran
	const size_t probe = text.find(PROBE_TOKEN);
	if (probe == std::string::npos)
	{
		check(false, "3 lexing really ran, known keyword has the C++ instruction-word style",
			std::string("probe token \"") + PROBE_TOKEN + "\" not found in " + samplePath);
	}
	else
	{
		const long long style = send(sci, SCI_GETSTYLEAT, static_cast<unsigned long>(probe), 0);
		check(style == SCE_C_WORD && style != 0,
			"3 lexing really ran, known keyword has the C++ instruction-word style",
			"byte " + std::to_string(probe) + " (\"return\"): SCI_GETSTYLEAT=" + std::to_string(style) +
				", expected SCE_C_WORD=" + std::to_string(SCE_C_WORD) + ", style 0 = " + std::to_string(style == 0));
	}

	// 4 - the style really comes from the XML
	const npp_styles::Style* wordStyle = sheet.lexerStyle(options.lexerName, SCE_C_WORD);
	const long long fore = send(sci, SCI_STYLEGETFORE, static_cast<unsigned long>(SCE_C_WORD), 0);
	if (!wordStyle)
	{
		check(false, "4 styling really came from the XML",
			"no WordsStyle with styleID=" + std::to_string(SCE_C_WORD) + " for lexer \"" + options.lexerName + "\"");
	}
	else
	{
		check(fore == wordStyle->fgColor,
			"4 styling really came from the XML",
			"SCI_STYLEGETFORE(" + std::to_string(SCE_C_WORD) + ")=" + std::to_string(fore) + " (" + hex(fore) + "), " +
				"XML fgColor of WordsStyle \"" + wordStyle->name + "\"=" + std::to_string(wordStyle->fgColor) + " (" + hex(wordStyle->fgColor) + ")");
	}

	// 5 - margin and marker
	send(sci, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
	send(sci, SCI_SETMARGINWIDTHN, 0, 60);
	const long long markerNumber = 5;
	const long long markerBit = 1LL << markerNumber;
	// SCI_MARKERADD returns the *previous* marker mask of the line, not the bit it set
	// (scintilla/src/Document.cxx:462-470), so the bit is checked against SCI_MARKERGET.
	const long long markerPrevious = send(sci, SCI_MARKERADD, 3, markerNumber);
	const long long markerMask = send(sci, SCI_MARKERGET, 3, 0);
	check((markerMask & markerBit) != 0,
		"5 margin + marker, SCI_MARKERGET has the bit set",
		"SCI_MARKERADD(line 3, marker " + std::to_string(markerNumber) + ") bit=" + std::to_string(markerBit) +
			", SCI_MARKERGET(line 3)=" + std::to_string(markerMask) + " (previous mask was " + std::to_string(markerPrevious) + ")");

	// 6 - annotations
	const std::string annotation = "npp spike annotation";
	send(sci, SCI_ANNOTATIONSETTEXT, 3, static_cast<long long>(reinterpret_cast<intptr_t>(annotation.c_str())));
	char buffer[1024] = {};
	const long long annotationLength = send(sci, SCI_ANNOTATIONGETTEXT, 3, static_cast<long long>(reinterpret_cast<intptr_t>(buffer)));
	const std::string roundTrip(buffer, static_cast<size_t>(annotationLength > 0 ? annotationLength : 0));
	check(roundTrip == annotation,
		"6 annotation round-trip, SCI_ANNOTATIONGETTEXT returns the same string",
		"set=\"" + annotation + "\", got=\"" + roundTrip + "\" (length " + std::to_string(annotationLength) + ")");

	// 7 - text width
	const long long width = send(sci, SCI_TEXTWIDTH, STYLE_LINENUMBER, static_cast<long long>(reinterpret_cast<intptr_t>("_9999")));
	check(width > 0,
		"7 SCI_TEXTWIDTH(STYLE_LINENUMBER, \"_9999\") > 0",
		"width=" + std::to_string(width) + " pixels");

	// 8 - the Notepad++ "user" (UDL) lexer loads and tokenizes a configured UDL.
	//
	// ORDER MATTERS (review finding R4): SCI_SETPROPERTY reaches the *currently installed*
	// lexer, so properties set before SCI_SETILEXER land on the previous lexer and the UDL
	// is never configured. Install the lexer first, then configure it.
	//
	// SCOPE, stated honestly (review findings R3 and R4): this is a load-and-colourise smoke
	// check. SCI_GETSTYLEAT is non-negative for every normal result, so it cannot prove that
	// colourisation happened, and it does NOT exercise the IsNumber/IsADigit path that the
	// self-recursive helper removal fixed: that needs a fully configured numeric UDL, which
	// this fixture does not build. See port/patches/README.md, which says the same.
	{
		ILexer5 *userLexer = CreateLexer("user");
		check(userLexer != nullptr,
			"8a CreateLexer(\"user\") returns the Notepad++ UDL lexer",
			userLexer != nullptr ? "non-null" : "null");
		if (userLexer != nullptr)
		{
			send(sci, SCI_SETILEXER, 0, static_cast<long long>(reinterpret_cast<intptr_t>(userLexer)));
			const long long userLexerId = send(sci, SCI_GETLEXER, 0, 0);
			check(userLexerId == SCLEX_USER,
				"8b the UDL lexer is the installed one",
				"SCI_GETLEXER=" + std::to_string(userLexerId) + " (SCLEX_USER=" + std::to_string(SCLEX_USER) + ")");

			// Now that the UDL lexer is installed, its properties reach it.
			const char *properties[][2] = {
				{"userDefine.1.desc", "SpikeUDL"},
				{"userDefine.1.ext", "spiketxt"},
				{"userDefine.1.keywords", "0"},
				{"userDefine.1.words", "3"},
				{"userDefine.1.comment", ""},
				{"userDefine.1.number", ""},
			};
			for (const auto &property : properties)
			{
				send(sci, SCI_SETPROPERTY, static_cast<long long>(reinterpret_cast<intptr_t>(property[0])),
					static_cast<long long>(reinterpret_cast<intptr_t>(property[1])));
			}
			char propertyValue[64] = {};
			const long long propertyLength = send(sci, SCI_GETPROPERTY, static_cast<long long>(reinterpret_cast<intptr_t>("userDefine.1.desc")),
				static_cast<long long>(reinterpret_cast<intptr_t>(propertyValue)));
			check(propertyLength == 8 && std::string(propertyValue) == "SpikeUDL",
				"8c a UDL property set after SCI_SETILEXER is visible to the installed lexer",
				"SCI_GETPROPERTY(\"userDefine.1.desc\")=\"" + std::string(propertyValue) + "\" (length " +
					std::to_string(propertyLength) + ", expected 8)");

			// Smoke check: a configured UDL tokenizes without crashing. Numeric tokens are
			// present because the recursion lived on the number path, but reaching it is not
			// guaranteed by this fixture.
			const std::string udlText = "SpikeUDL 12345 0x1f 12.5 -7 abc123\n";
			send(sci, SCI_SETTEXT, 0, static_cast<long long>(reinterpret_cast<intptr_t>(udlText.c_str())));
			send(sci, SCI_COLOURISE, 0, -1);
			const long long characterCount = send(sci, SCI_GETLENGTH, 0, 0);
			check(characterCount == static_cast<long long>(udlText.size()),
				"8d a configured UDL tokenizes without crashing (smoke check, not recursion coverage)",
				"SCI_GETLENGTH=" + std::to_string(characterCount) + " after SCI_COLOURISE, expected " +
					std::to_string(udlText.size()));
		}
	}

	// Not an assertion, but reported: which language does Scintilla think it is using?
	char language[64] = {};
	const long long languageLength = send(sci, SCI_GETLEXERLANGUAGE, 0, static_cast<long long>(reinterpret_cast<intptr_t>(language)));
	std::printf("INFO  SCI_GETLEXERLANGUAGE=\"%.*s\" (length %lld)\n", static_cast<int>(languageLength > 0 ? languageLength : 0), language, languageLength);

	std::printf("%s  %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}

struct AppContext
{
	std::string text;
	std::string stylesPath;
	std::string lexerName;
};

void onActivate(GtkApplication* application, gpointer userData)
{
	AppContext* context = static_cast<AppContext*>(userData);

	GtkWidget* window = gtk_application_window_new(application);
	gtk_window_set_title(GTK_WINDOW(window), "Notepad++ P0 spike - Scintilla GTK + Lexilla + stylers.model.xml");
	gtk_window_set_default_size(GTK_WINDOW(window), 900, 700);

	npp_styles::StyleSheet sheet;
	Editor editor = createEditor(context->text, context->stylesPath, context->lexerName, sheet);
	if (!editor.sci)
	{
		std::fprintf(stderr, "FAIL  editor setup: %s\n", editor.error.c_str());
		gtk_window_close(GTK_WINDOW(window));
		return;
	}

	gtk_container_add(GTK_CONTAINER(window), GTK_WIDGET(editor.sci));
	gtk_widget_show_all(window);

	// Evidence that the widget really made it into a realized window.
	while (gtk_events_pending())
		gtk_main_iteration();
	std::printf("INFO  window realized=%d visible=%d, Scintilla widget realized=%d\n",
		gtk_widget_get_realized(window) ? 1 : 0,
		gtk_widget_get_visible(window) ? 1 : 0,
		gtk_widget_get_realized(GTK_WIDGET(editor.sci)) ? 1 : 0);
}

void printUsage(const char* program)
{
	std::printf("usage: %s [--self-test] [--styles <stylers.xml>] [--lexer <name>] [file]\n", program);
}

}  // namespace

int main(int argc, char** argv)
{
	Options options;
	for (int i = 1; i < argc; ++i)
	{
		const std::string argument = argv[i];
		if (argument == "--self-test")
			options.selfTest = true;
		else if (argument == "--styles" && i + 1 < argc)
			options.stylesPath = argv[++i];
		else if (argument == "--lexer" && i + 1 < argc)
			options.lexerName = argv[++i];
		else if (argument == "--help" || argument == "-h")
		{
			printUsage(argv[0]);
			return 0;
		}
		else if (!argument.empty() && argument[0] == '-')
		{
			printUsage(argv[0]);
			return 2;
		}
		else
			options.file = argument;
	}

	if (options.selfTest)
	{
		if (!gtk_init_check(nullptr, nullptr))
		{
			std::fprintf(stderr, "FAIL  gtk_init_check() failed: no display available\n");
			return 2;
		}
		return runSelfTest(options);
	}

	AppContext context;
	context.stylesPath = options.stylesPath;
	context.lexerName = options.lexerName;
	if (options.file.empty())
	{
		bool readable = false;
		options.file = findSampleFile(readable);
		context.text = readFile(options.file, readable);
		if (!readable)
		{
			std::fprintf(stderr, "FAIL  cannot read %s\n", options.file.c_str());
			return 2;
		}
	}
	else
	{
		bool readable = false;
		context.text = readFile(options.file, readable);
		if (!readable)
		{
			std::fprintf(stderr, "FAIL  cannot read %s\n", options.file.c_str());
			return 2;
		}
	}

	GtkApplication* application = gtk_application_new("org.notepadplusplus.p0spike", G_APPLICATION_NON_UNIQUE);
	g_signal_connect(application, "activate", G_CALLBACK(onActivate), &context);
	// Only the program name is handed to GApplication: the file name is ours, not a
	// document that GApplication should try to open.
	char* applicationArgv[] = { argv[0], nullptr };
	const int status = g_application_run(G_APPLICATION(application), 1, applicationArgv);
	g_object_unref(application);
	return status;
}
