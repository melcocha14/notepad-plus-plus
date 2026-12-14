// t_localization.cpp - standalone harness for the native-lang speaker
// PowerEditor/src/localization.{h,cpp}, adopted into the Linux port in
// phase P1 (port/PORT-PLAN.md §4).
//
// This is the REAL module, not a shape copy: the test links
// PowerEditor/src/localization.cpp directly. Since the P1 seam adoption that
// translation unit compiles on Linux with no Windows GUI at all, so every case
// below exercises the production code paths:
//
//   * the XML surface of NativeLangSpeaker (everything that walks the
//     native-lang file through NppXml/pugixml): init() with its RTL handling,
//     the english.xml skip rule (via the POSIX strcasecmp replacement of the
//     marked _stricmp), the string table getters, and the '&' accelerator
//     purification of menu strings;
//   * the two documented Linux no-op branches that have an observable:
//     changeDlgLang()'s titleOut extraction and messageBox()'s IDCANCEL stub;
//   * getMainMenuEntryName()'s Linux replacement of GetMenuString(): the
//     entry text comes from the <Menu><Main><Entries> XML the module itself
//     would translate the menu from, falling back to the caller's default.
//
// The GUI-only paths (GetMenuString/ModifyMenu/SetWindowText/...) have no
// Linux replacement yet by design (no menu/dialog widget exists), so they
// cannot and must not be tested here; the seam makes any accidental call a
// compile error.
//
// Link note: localization.h declares string2wstring()/wstring2string() on
// Linux (Common.h is not includable under the seam). The definitions below
// mirror the portable branches of MISC/Common/Common.cpp:883 (commit
// 86c654829): every codepage argument is treated as UTF-8, terminator
// excluded, invalid bytes become U+FFFD.
//
// Exit code 0 = every case passed, 1 = at least one case failed.

#include "localization.h"
#include <npp_unicode.h>

#include <unistd.h>  // ::getpid, for the unique temp-directory name

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

// Link-time completion of the two conversions localization.h declares on
// Linux; see the header comment for the mirrored Common.cpp semantics. They
// MUST have external linkage: localization.cpp's portable branches call them,
// so the definitions have to satisfy those references.
std::wstring string2wstring(const std::string& rString, UINT codepage)
{
	(void)codepage;
	return npp::unicode::utf8ToWide(rString);
}

std::string wstring2string(const std::wstring& rwString, UINT codepage)
{
	(void)codepage;
	return npp::unicode::wideToUtf8(rwString);
}

// Win32 result value the documented Linux stub of messageBox() returns
// (IDCANCEL = 2, the SDK value; the seam deliberately does not define IDC_*).
#ifndef IDCANCEL
#define IDCANCEL 2
#endif

namespace {

int g_caseCount = 0;
int g_failureCount = 0;

void report(const char* name, bool ok, const std::string& observed)
{
    ++g_caseCount;
    if (ok)
        std::printf("PASS  %-36s %s\n", name, observed.c_str());
    else
    {
        ++g_failureCount;
        std::printf("FAIL  %-36s %s\n", name, observed.c_str());
    }
}

void reportEq(const char* name, const std::wstring& observed, const std::wstring& expected)
{
    report(name, observed == expected, "got \"" + npp::unicode::wideToUtf8(observed) + "\"");
}

void reportEq(const char* name, const std::string& observed, const std::string& expected)
{
    report(name, observed == expected, "got \"" + observed + "\"");
}

// A native-lang fixture with one language entry, menu entries in the three
// shapes purifyMenuString() knows (plain '&', CJK "(&x)" and escaped "&&"),
// an ellipsis, and one node of each getter's tree. Attribute values are
// entity-escaped exactly as the real english.xml/french.xml files are.
const char kFixture[] =
"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
"<NotepadPlus>\n"
"\t<Native-Langue name=\"Fran&#231;ais\" filename=\"french.xml\" RTL=\"yes\">\n"
"\t\t<Menu>\n"
"\t\t\t<Main>\n"
"\t\t\t\t<Entries>\n"
"\t\t\t\t\t<Item menuId=\"file\" name=\"&amp;Fichier\"/>\n"
"\t\t\t\t</Entries>\n"
"\t\t\t\t<Commands>\n"
"\t\t\t\t\t<Item id=\"42001\" name=\"Nouveau\"/>\n"
"\t\t\t\t\t<Item id=\"42002\" name=\"Ouvri(&amp;r)...\"/>\n"
"\t\t\t\t\t<Item id=\"42003\" name=\"R&amp;&amp;echerche...\"/>\n"
"\t\t\t\t</Commands>\n"
"\t\t\t\t<SubEntries>\n"
"\t\t\t\t\t<Item subMenuId=\"file-openFolder\" name=\"Ouvrir un dossier\"/>\n"
"\t\t\t\t</SubEntries>\n"
"\t\t\t</Main>\n"
"\t\t\t<TabBar>\n"
"\t\t\t\t<Item CMDID=\"1\" name=\"Fermer\"/>\n"
"\t\t\t</TabBar>\n"
"\t\t</Menu>\n"
"\t\t<Dialog>\n"
"\t\t\t<ShortcutMapper>\n"
"\t\t\t\t<AboutCategory name=\"&#192; propos\"/>\n"
"\t\t\t\t<MainCommandNames>\n"
"\t\t\t\t\t<Item id=\"1\" name=\"Nom de la commande\"/>\n"
"\t\t\t\t</MainCommandNames>\n"
"\t\t\t</ShortcutMapper>\n"
"\t\t\t<Find titleFind=\"Rechercher\" titleReplace=\"Remplacer\">\n"
"\t\t\t\t<Menu>\n"
"\t\t\t\t\t<Item id=\"1726\" name=\"&#201;changer\"/>\n"
"\t\t\t\t</Menu>\n"
"\t\t\t</Find>\n"
"\t\t\t<StyleConfig title=\"Style\">\n"
"\t\t\t\t<Item id=\"2\" name=\"Annuler\"/>\n"
"\t\t\t</StyleConfig>\n"
"\t\t\t<DoSaveOrNot title=\"Enregistrer ?\">\n"
"\t\t\t\t<Item id=\"1761\" name=\"Le fichier a &#233;t&#233; modifi&#233;.\"/>\n"
"\t\t\t</DoSaveOrNot>\n"
"\t\t</Dialog>\n"
"\t\t<MessageBox>\n"
"\t\t\t<DoSaveOrNot title=\"TitreMsg\" message=\"Message $INT_REPLACE$\"/>\n"
"\t\t</MessageBox>\n"
"\t\t<MiscStrings>\n"
"\t\t\t<common-error value=\"Erreur\"/>\n"
"\t\t</MiscStrings>\n"
"\t\t<ProjectManager>\n"
"\t\t\t<Menus>\n"
"\t\t\t\t<WorkspaceMenu>\n"
"\t\t\t\t\t<Item id=\"0\" name=\"Espace de travail\"/>\n"
"\t\t\t\t</WorkspaceMenu>\n"
"\t\t\t</Menus>\n"
"\t\t</ProjectManager>\n"
"\t</Native-Langue>\n"
"</NotepadPlus>\n";

const char kFixtureNoRtl[] =
"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
"<NotepadPlus>\n"
"\t<Native-Langue name=\"English\" filename=\"english_customizable.xml\">\n"
"\t</Native-Langue>\n"
"</NotepadPlus>\n";

const char kFixtureEditZoneNo[] =
"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
"<NotepadPlus>\n"
"\t<Native-Langue name=\"Hebrew\" filename=\"hebrew.xml\" RTL=\"yes\" editZoneRTL=\"no\">\n"
"\t</Native-Langue>\n"
"</NotepadPlus>\n";

const char kFixtureEnglish[] =
"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
"<NotepadPlus>\n"
"\t<Native-Langue name=\"English\" filename=\"english.xml\">\n"
"\t\t<MiscStrings>\n"
"\t\t\t<common-error value=\"Error\"/>\n"
"\t\t</MiscStrings>\n"
"\t</Native-Langue>\n"
"</NotepadPlus>\n";

class TempDir
{
public:
    TempDir()
    {
        _path = std::filesystem::temp_directory_path() /
            ("npp-t-localization-" + std::to_string(::getpid()) + "-" + std::to_string(s_counter++));
        std::filesystem::create_directories(_path);
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(_path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::filesystem::path path() const { return _path; }
    std::wstring file(const char* name) const { return (_path / name).wstring(); }

private:
    static int s_counter;
    std::filesystem::path _path;
};

int TempDir::s_counter = 0;

// A caller-supplied dialog handle; on Linux changeDlgLang() never dereferences
// it (there is no window system), it only must be non-null to match the
// Windows body's guard.
HWND kDummyDlg = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x1));

}  // namespace

int main()
{
    TempDir tempDir;

    // The fixture goes through the REAL file path: loadFileNativeLang() is the
    // loader NppParameters uses for nativeLang files (cdata + escapes + eol +
    // comments + declaration), applied to a UTF-8 file on disk.
    {
        std::ofstream f(tempDir.path() / "french.xml", std::ios::binary);
        f << kFixture;
    }

    NppXml::Document doc = new pugi::xml_document();
    bool loaded = NppXml::loadFileNativeLang(doc, tempDir.file("french.xml").c_str());
    report("fixture_loads", loaded && doc->root().first_child(), loaded ? "loaded from disk" : "load failed");

    // ---- init(): RTL attributes and filename --------------------------------

    NativeLangSpeaker sp;
    sp.init(doc);

    report("init_rtl", sp.isRTL() == true, "RTL=\"yes\" -> isRTL true");
    report("init_edit_zone_rtl_default", sp.isEditZoneRTL() == true,
        "no editZoneRTL attribute under RTL=\"yes\" -> editZoneRTL true");
    reportEq("init_filename", std::string(sp.getFileName()), std::string("french.xml"));
    report("init_lang_encoding", NativeLangSpeaker::getLangEncoding() == CP_UTF8,
        "getLangEncoding() == CP_UTF8 (" + std::to_string(CP_UTF8) + ")");

    {
        NppXml::Document d2 = new pugi::xml_document();
        (void)d2->load_string(kFixtureEditZoneNo);
        NativeLangSpeaker s2;
        s2.init(d2);
        report("init_edit_zone_rtl_no", s2.isRTL() && s2.isEditZoneRTL() == false,
            "editZoneRTL=\"no\" -> editZoneRTL false");

        NppXml::Document d3 = new pugi::xml_document();
        (void)d3->load_string(kFixtureNoRtl);
        NativeLangSpeaker s3;
        s3.init(d3);
        report("init_no_rtl", s3.isRTL() == false && s3.isEditZoneRTL() == false,
            "no RTL attribute -> both false");
        delete d3;
        delete d2;
    }

    // ---- the english.xml skip rule (strcasecmp replacing _stricmp) -----------

    {
        NppXml::Document dEn = new pugi::xml_document();
        (void)dEn->load_string(kFixtureEnglish);
        NativeLangSpeaker sEn;
        sEn.init(dEn);  // loadIfEnglish defaults to false
        reportEq("english_xml_skipped", std::string(sEn.getFileName()), std::string("english.xml"));
        report("english_xml_native_lang_cleared",
            !bool(sEn.getNativeLang()) ? "cleared" : "still set",
            "empty _nativeLang");
        reportEq("english_xml_lookup_falls_back",
            sEn.getLocalizedStrFromID("common-error", std::wstring(L"default")),
            std::wstring(L"default"));

        // loadIfEnglish = true keeps the English tree: the caller explicitly
        // asked for it.
        NppXml::Document dEn2 = new pugi::xml_document();
        (void)dEn2->load_string(kFixtureEnglish);
        NativeLangSpeaker sEn2;
        sEn2.init(dEn2, true);
        reportEq("english_xml_kept_when_requested",
            sEn2.getLocalizedStrFromID("common-error", std::wstring(L"default")),
            std::wstring(L"Error"));
        delete dEn2;
        delete dEn;
    }

    // ---- a non-existent file ------------------------------------------------

    {
        NppXml::Document dMissing = new pugi::xml_document();
        bool ok = NppXml::loadFileNativeLang(dMissing, tempDir.file("does-not-exist.xml").c_str());
        report("missing_file_load_fails", ok == false, "loadFileNativeLang -> false");
        NativeLangSpeaker sMissing;
        sMissing.init(dMissing);
        reportEq("missing_file_lookup_falls_back",
            sMissing.getLocalizedStrFromID("common-error", std::wstring(L"default")),
            std::wstring(L"default"));
        delete dMissing;
    }

    // ---- getLocalizedStrFromID, both overloads -------------------------------

    reportEq("localized_str_hit",
        sp.getLocalizedStrFromID("common-error", std::wstring(L"default")),
        std::wstring(L"Erreur"));
    reportEq("localized_str_miss",
        sp.getLocalizedStrFromID("no-such-key", std::wstring(L"default")),
        std::wstring(L"default"));
    reportEq("localized_str_hit_narrow",
        sp.getLocalizedStrFromID("common-error", std::string("dflt")),
        std::string("Erreur"));
    reportEq("localized_str_miss_narrow",
        sp.getLocalizedStrFromID("no-such-key", std::string("dflt")),
        std::string("dflt"));

    // ---- menu strings and the '&' accelerator purification -------------------

    reportEq("menu_string_plain",
        sp.getNativeLangMenuString(42001, L"fallback"),
        std::wstring(L"Nouveau"));
    reportEq("menu_string_missing",
        sp.getNativeLangMenuString(99999, L"fallback"),
        std::wstring(L"fallback"));
    // removeMarkAnd = false keeps the attribute exactly as parsed.
    reportEq("menu_string_ampersand_kept",
        sp.getNativeLangMenuString(42002, L"", false),
        std::wstring(L"Ouvri(&r)..."));
    // CJK form: "(&r)" removed, then the trailing "..." removed.
    reportEq("menu_string_ampersand_cjk_purified",
        sp.getNativeLangMenuString(42002, L"", true),
        std::wstring(L"Ouvri"));
    // escaped "&&" collapses to '&': the upstream loop erases the second
    // ampersand of the pair and skips the first, so one '&' survives (the
    // upstream comment calls this "transform && to &"), then the trailing
    // "..." is removed. The expectation pins the upstream behaviour, not the
    // comment's intuition.
    reportEq("menu_string_double_ampersand_purified",
        sp.getNativeLangMenuString(42003, L"", true),
        std::wstring(L"R&echerche"));

    // ---- sub menus, shortcut mapper, dialog titles ---------------------------

    reportEq("submenu_entry_hit",
        sp.getSubMenuEntryName("file-openFolder"),
        std::wstring(L"Ouvrir un dossier"));
    reportEq("submenu_entry_miss", sp.getSubMenuEntryName("file-nothing"), std::wstring(L""));

    reportEq("shortcut_name_hit", sp.getShortcutNameString(1), std::wstring(L"Nom de la commande"));
    reportEq("shortcut_name_miss", sp.getShortcutNameString(999), std::wstring(L""));

    reportEq("shortcut_mapper_hit",
        sp.getShortcutMapperLangStr("AboutCategory", L"def"),
        std::wstring(L"À propos"));
    reportEq("shortcut_mapper_miss",
        sp.getShortcutMapperLangStr("NoSuchCategory", L"def"),
        std::wstring(L"def"));

    // ---- changeDlgLang(): the titleOut observable ----------------------------

    {
        char titleOut[128] = {};
        // StyleConfig carries a plain "title" attribute -- the one the
        // Windows body and the Linux branch both read for titleOutTag = null.
        bool ok = sp.changeDlgLang(kDummyDlg, "StyleConfig", titleOut, sizeof(titleOut));
        reportEq("changeDlgLang_title", std::string(titleOut), std::string("Style"));
        report("changeDlgLang_found", ok, "dialog found");

        std::memset(titleOut, 0, sizeof(titleOut));
        ok = sp.changeDlgLang(kDummyDlg, "NoSuchDialog", titleOut, sizeof(titleOut));
        reportEq("changeDlgLang_missing_dialog", std::string(titleOut), std::string(""));
        report("changeDlgLang_missing_returns_false", ok == false, "not found");

        std::memset(titleOut, 0, sizeof(titleOut));
        (void)sp.changeDlgLang(kDummyDlg, "Find", titleOut, sizeof(titleOut), "titleReplace");
        reportEq("changeDlgLang_custom_title_tag", std::string(titleOut), std::string("Remplacer"));
    }

    // ---- getDoSaveOrNotStrings ------------------------------------------------

    {
        std::wstring title, msg;
        bool ok = sp.getDoSaveOrNotStrings(title, msg);
        report("do_save_or_not_found", ok, ok ? "found" : "not found");
        reportEq("do_save_or_not_title", title, std::wstring(L"Enregistrer ?"));
        reportEq("do_save_or_not_msg", msg, std::wstring(L"Le fichier a été modifié."));

        std::wstring title2, msg2;
        // A speaker with a native-lang file that has no <Dialog><DoSaveOrNot>
        // node at all: the search must fail and touch no output.
        NppXml::Document dNoDlg = new pugi::xml_document();
        (void)dNoDlg->load_string(kFixtureNoRtl);
        NativeLangSpeaker sNoDlg;
        sNoDlg.init(dNoDlg);
        report("do_save_or_not_missing", sNoDlg.getDoSaveOrNotStrings(title2, msg2) == false,
            "no such dialog -> false");
        reportEq("do_save_or_not_missing_title_untouched", title2, std::wstring(L""));
        reportEq("do_save_or_not_missing_msg_untouched", msg2, std::wstring(L""));
        delete dNoDlg;
    }

    // ---- getMsgBoxLang --------------------------------------------------------

    {
        std::wstring title, msg;
        bool ok = sp.getMsgBoxLang("DoSaveOrNot", title, msg);
        report("msgbox_lang_found", ok, ok ? "found" : "not found");
        reportEq("msgbox_lang_title", title, std::wstring(L"TitreMsg"));
        reportEq("msgbox_lang_message", msg, std::wstring(L"Message $INT_REPLACE$"));

        std::wstring title2, msg2;
        report("msgbox_lang_missing", sp.getMsgBoxLang("NoSuchBox", title2, msg2) == false,
            "no such tag -> false");
    }

    // ---- messageBox: the documented IDCANCEL stub ------------------------------

    report("messagebox_stub_returns_cancel",
        sp.messageBox("DoSaveOrNot", nullptr, L"default message", L"default title", 0, 42) == IDCANCEL,
        "Linux stub answers IDCANCEL (2), never a fabricated confirmation");

    // ---- getMainMenuEntryName: XML replaces GetMenuString ----------------------

    {
        NativeLangSpeaker sMenu;
        sMenu.init(doc);

        std::wstring dest(L"untouched");
        sMenu.getMainMenuEntryName(dest, nullptr, "file", L"File");
        reportEq("main_menu_entry_translated", dest, std::wstring(L"Fichier"));

        // Second call is served from the cache, same value.
        std::wstring dest2(L"untouched");
        sMenu.getMainMenuEntryName(dest2, nullptr, "file", L"File");
        reportEq("main_menu_entry_cached", dest2, std::wstring(L"Fichier"));

        // No <Entries> item for "view": the caller's English default, with the
        // same '&' cleanup the Windows body applies to GetMenuString's result.
        std::wstring dest3(L"untouched");
        sMenu.getMainMenuEntryName(dest3, nullptr, "view", L"&View");
        reportEq("main_menu_entry_default", dest3, std::wstring(L"View"));

        // "about" is not in g_menuFolderPositions: it goes through the
        // ShortcutMapper category string.
        std::wstring dest4(L"untouched");
        sMenu.getMainMenuEntryName(dest4, nullptr, "about", L"About");
        reportEq("main_menu_entry_about", dest4, std::wstring(L"À propos"));
    }

    // ---- getDlgLangMenuStr / getCmdLangStr / project panel / attrs --------------

    reportEq("dlg_lang_menu_str",
        sp.getDlgLangMenuStr("Dialog", "Find", 1726, L"def"),
        std::wstring(L"Échanger"));
    reportEq("dlg_lang_menu_str_miss",
        sp.getDlgLangMenuStr("Dialog", "Find", 9999, L"def"),
        std::wstring(L"def"));

    // getCmdLangStr() walks the nodeNames chain and then iterates the DIRECT
    // "Item" children of the final node (StyleConfig has them; Find's Items
    // live under its <Menu>, which getDlgLangMenuStr() handles instead).
    reportEq("cmd_lang_str",
        sp.getCmdLangStr({"Dialog", "StyleConfig"}, 2, L"def"),
        std::wstring(L"Annuler"));
    reportEq("cmd_lang_str_miss",
        sp.getCmdLangStr({"Dialog", "NoSuch"}, 2, L"def"),
        std::wstring(L"def"));

    reportEq("project_panel_menu_str",
        sp.getProjectPanelLangMenuStr("WorkspaceMenu", 0, L"def"),
        std::wstring(L"Espace de travail"));
    reportEq("project_panel_menu_str_miss",
        sp.getProjectPanelLangMenuStr("NoSuchMenu", 0, L"def"),
        std::wstring(L"def"));

    reportEq("attr_name_str",
        sp.getAttrNameStr(L"def", "Dialog", "StyleConfig", "title"),
        std::wstring(L"Style"));
    reportEq("attr_name_str_miss",
        sp.getAttrNameStr(L"def", "Dialog", "NoSuch", "title"),
        std::wstring(L"def"));

    {
        NppXml::Element dlgNode = NppXml::firstChildElement(sp.getNativeLang(), "Dialog");
        NppXml::Element saveNode = NppXml::firstChildElement(dlgNode, "DoSaveOrNot");
        reportEq("attr_name_by_id_str",
            NativeLangSpeaker::getAttrNameByIdStr(L"def", saveNode, "1761"),
            std::wstring(L"Le fichier a été modifié."));
        reportEq("attr_name_by_id_str_miss",
            NativeLangSpeaker::getAttrNameByIdStr(L"def", saveNode, "42"),
            std::wstring(L"def"));
    }

    delete doc;

    std::printf("\n%d cases, %d failures\n", g_caseCount, g_failureCount);
    return g_failureCount == 0 ? 0 : 1;
}
