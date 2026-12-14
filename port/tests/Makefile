# Unit tests for the portable UTF-8 <-> wide converter of the Linux port.
#
#   make            build ./t_unicode
#   make test       build and run the test binary (exit code 0 = all cases passed)
#   make sanitize   build and run under AddressSanitizer + UndefinedBehaviorSanitizer
#   make clean      remove the build artefacts
#
# Nothing outside port/tests/ and PowerEditor/src/platform/ is read or written.
#
# NOTE: this is a GNU Makefile, not a shell script. The "shellcheck shell=make"
# directive tells the linter to leave the unquoted word splitting of the compiler
# command lines alone.
# shellcheck shell=make

CXX ?= g++

PLATFORM_DIR := ../../PowerEditor/src/platform

CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Werror
CXXFLAGS += -I$(PLATFORM_DIR)

TARGET := t_unicode
SOURCES := t_unicode.cpp $(PLATFORM_DIR)/npp_unicode.cpp
HEADERS := $(PLATFORM_DIR)/npp_unicode.h

# Standalone harness for the four portable WcharMbcsConvertor methods
# (port/converters-spec.md). It replicates the StringBuffer sizeTo/_dataLen
# semantics and the portable branch shape; it does NOT include or link the
# application (Common.h drags in the Win32 surface).
CONVERTERS_TARGET := t_converters
CONVERTERS_SOURCES := t_converters.cpp $(PLATFORM_DIR)/npp_unicode.cpp
CONVERTERS_HEADERS := $(PLATFORM_DIR)/npp_unicode.h

.PHONY: all test sanitize clean

all: $(TARGET) $(CONVERTERS_TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

$(CONVERTERS_TARGET): $(CONVERTERS_SOURCES) $(CONVERTERS_HEADERS)
	$(CXX) $(CXXFLAGS) $(CONVERTERS_SOURCES) -o $@

test: $(TARGET) $(CONVERTERS_TARGET)
	./$(TARGET)
	./$(CONVERTERS_TARGET)

# The sanitizer build proves that the converter never reads or writes out of
# bounds, also for the ill-formed and truncated input cases.
sanitize: $(SOURCES) $(CONVERTERS_SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(SOURCES) -o $(TARGET)_asan
	./$(TARGET)_asan
	$(CXX) $(CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(CONVERTERS_SOURCES) -o $(CONVERTERS_TARGET)_asan
	./$(CONVERTERS_TARGET)_asan

clean:
	rm -f $(TARGET) $(TARGET)_asan $(CONVERTERS_TARGET) $(CONVERTERS_TARGET)_asan

# ---------------------------------------------------------------------------
# t_utf8_16 — standalone harness for the byte-level UTF-16 <-> UTF-8 file
# converter (PowerEditor/src/Utf8_16.{h,cpp}). This one links the REAL module:
# since the P1 seam adoption the translation unit compiles on Linux with no
# Windows header at all. Appended below the original rules; the original
# targets above are extended by extra prerequisites, not rewritten.
# ---------------------------------------------------------------------------

SRC_DIR := ../../PowerEditor/src
UTF816_TARGET := t_utf8_16
UTF816_SOURCES := t_utf8_16.cpp $(SRC_DIR)/Utf8_16.cpp
UTF816_HEADERS := $(SRC_DIR)/Utf8_16.h

CXXFLAGS += -I$(SRC_DIR)

$(UTF816_TARGET): $(UTF816_SOURCES) $(UTF816_HEADERS)
	$(CXX) $(CXXFLAGS) $(UTF816_SOURCES) -o $@

.PHONY: t_utf8_16_run t_utf8_16_sanitize_run

t_utf8_16_run: $(UTF816_TARGET)
	./$(UTF816_TARGET)

$(UTF816_TARGET)_asan: $(UTF816_SOURCES) $(UTF816_HEADERS)
	$(CXX) $(CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(UTF816_SOURCES) -o $@

t_utf8_16_sanitize_run: $(UTF816_TARGET)_asan
	./$(UTF816_TARGET)_asan

# Extra prerequisites extend the original targets (GNU make merges the
# prerequisite lists of repeated single-colon targets; the original recipes
# are untouched and keep running in their original order).
all: $(UTF816_TARGET)
test: t_utf8_16_run
sanitize: t_utf8_16_sanitize_run
clean: t_utf8_16_clean

.PHONY: t_utf8_16_clean
t_utf8_16_clean:
	rm -f $(UTF816_TARGET) $(UTF816_TARGET)_asan

# ---------------------------------------------------------------------------
# t_localization — standalone harness for the native-lang speaker
# (PowerEditor/src/localization.{h,cpp}). Appended below the original rules;
# the original targets above are extended by extra prerequisites, not
# rewritten.
# ---------------------------------------------------------------------------

LOCALIZATION_TARGET := t_localization
LOCALIZATION_SOURCES := t_localization.cpp $(SRC_DIR)/localization.cpp \
	$(PLATFORM_DIR)/npp_unicode.cpp
LOCALIZATION_HEADERS := $(SRC_DIR)/localization.h $(SRC_DIR)/NppXml.h

# Extra include paths for this target: -I$(SRC_DIR)/pugixml for
# <pugixml.hpp>, -I$(SRC_DIR)/ScintillaComponent for UserDefineResource.h,
# and -I$(SRC_DIR)/platform/compat so that the
# #include <windows.h> inside localization.h resolves to the seam.
CXXFLAGS += -I$(SRC_DIR)/pugixml -I$(SRC_DIR)/ScintillaComponent -I$(SRC_DIR)/platform/compat

# -std=c++20: NppXml.h uses C++20 concepts requires-clauses; the Windows
# product is built at the same standard (LanguageStandard stdcpp20 in
# notepadPlus.Cpp.props). The -std=c++17 from CXXFLAGS above must not win,
# so it is filtered out of this target's command line.
LOCALIZATION_CXXFLAGS := -std=c++20 $(filter-out -std=c++17,$(CXXFLAGS))

$(LOCALIZATION_TARGET): $(LOCALIZATION_SOURCES) $(LOCALIZATION_HEADERS)
	$(CXX) $(LOCALIZATION_CXXFLAGS) $(LOCALIZATION_SOURCES) -o $@

.PHONY: t_localization_run t_localization_sanitize_run

t_localization_run: $(LOCALIZATION_TARGET)
	./$(LOCALIZATION_TARGET)

$(LOCALIZATION_TARGET)_asan: $(LOCALIZATION_SOURCES) $(LOCALIZATION_HEADERS)
	$(CXX) $(LOCALIZATION_CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(LOCALIZATION_SOURCES) -o $@

t_localization_sanitize_run: $(LOCALIZATION_TARGET)_asan
	./$(LOCALIZATION_TARGET)_asan

all: $(LOCALIZATION_TARGET)
test: t_localization_run
sanitize: t_localization_sanitize_run
clean: t_localization_clean

.PHONY: t_localization_clean
t_localization_clean:
	rm -f $(LOCALIZATION_TARGET) $(LOCALIZATION_TARGET)_asan

# ---------------------------------------------------------------------------
# t_common — standalone harness for the shared helpers
# (PowerEditor/src/MISC/Common/Common.{h,cpp}). Appended below the original
# rules; the original targets above are extended by extra prerequisites, not
# rewritten.
# ---------------------------------------------------------------------------

COMMON_TARGET := t_common
COMMON_SOURCES := t_common.cpp $(SRC_DIR)/MISC/Common/Common.cpp \
	$(SRC_DIR)/MISC/sha2/sha-256.cpp \
	$(PLATFORM_DIR)/npp_unicode.cpp
COMMON_HEADERS := $(SRC_DIR)/MISC/Common/Common.h

# Include paths for this target: -I$(SRC_DIR)/platform/compat so that the
# #include <windows.h> in Common.h resolves to the seam; -I$(PLATFORM_DIR)
# for <npp_unicode.h>; -I$(SRC_DIR)/MISC/sha2 for sha-256.h (Common.cpp's
# portable nppCopyDataDigest keeps it).
COMMON_CXXFLAGS := -std=c++20 $(filter-out -std=c++17,$(CXXFLAGS)) \
	-I$(SRC_DIR)/platform/compat -I$(PLATFORM_DIR) -I$(SRC_DIR)/MISC/sha2 \
	-I$(SRC_DIR)/MISC/Common

$(COMMON_TARGET): $(COMMON_SOURCES) $(COMMON_HEADERS)
	$(CXX) $(COMMON_CXXFLAGS) $(COMMON_SOURCES) -o $@

.PHONY: t_common_run t_common_sanitize_run

t_common_run: $(COMMON_TARGET)
	./$(COMMON_TARGET)

$(COMMON_TARGET)_asan: $(COMMON_SOURCES) $(COMMON_HEADERS)
	$(CXX) $(COMMON_CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(COMMON_SOURCES) -o $@

t_common_sanitize_run: $(COMMON_TARGET)_asan
	./$(COMMON_TARGET)_asan

all: $(COMMON_TARGET)
test: t_common_run
sanitize: t_common_sanitize_run
clean: t_common_clean

.PHONY: t_common_clean
t_common_clean:
	rm -f $(COMMON_TARGET) $(COMMON_TARGET)_asan

# ---------------------------------------------------------------------------
# t_buffer — standalone harness for the portable helpers of
# PowerEditor/src/ScintillaComponent/Buffer.{h,cpp} (the P1 seam adoption).
# Appended below the original rules; the original targets above are extended
# by extra prerequisites, not rewritten.
#
# The harness includes the REAL Buffer.cpp (not a copy), so its flags must
# match the measurement: -std=c++20 and -I platform/compat so that the
# #include <windows.h> inside Buffer.h resolves to the seam.
# ---------------------------------------------------------------------------
BUFFER_TARGET := t_buffer
# Buffer.cpp calls Common.cpp's portable file helpers (doesFileExist,
# getFileAttributesExWithTimeout, pathAppend, writeLog, ...), so the real
# Common.cpp is linked too (plus the npp_unicode primitives and sha-256 it
# needs), exactly like the t_common target above.
BUFFER_SOURCES := t_buffer.cpp $(SRC_DIR)/MISC/Common/Common.cpp \
	$(SRC_DIR)/MISC/sha2/sha-256.cpp \
	$(SRC_DIR)/Utf8_16.cpp \
	$(SRC_DIR)/EncodingMapper.cpp \
	$(PLATFORM_DIR)/npp_unicode.cpp
BUFFER_HEADERS := $(SRC_DIR)/ScintillaComponent/Buffer.h

# Include paths: -I$(SRC_DIR)/platform/compat for the seam; the Scintilla and
# uchardet headers Buffer.cpp includes; lexilla/include and scintilla/include
# for the lexer API headers (the libraries themselves are not linked — the
# harness provides link doubles, see the t_buffer.cpp header comment).
# -O0: the harness links the real Buffer.cpp together with link doubles for
# its not-yet-ported class dependencies (see the t_buffer.cpp header comment);
# at -O2 GCC's interprocedural analysis sees through the doubles and rejects
# unreachable code paths the doubles never serve. -Wall -Wextra -Werror stay.
BUFFER_CXXFLAGS := -std=c++20 -O0 -Wall -Wextra -Werror \
	-I$(SRC_DIR)/platform/compat -I$(PLATFORM_DIR) -I$(SRC_DIR)/MISC/sha2 \
	-I$(SRC_DIR)/ScintillaComponent \
	-I$(SRC_DIR) \
	-I$(SRC_DIR)/MISC \
	-I$(SRC_DIR)/MISC/Common \
	-I$(SRC_DIR)/MISC/Exception \
	-I$(SRC_DIR)/MISC/PluginsManager \
	-I$(SRC_DIR)/MISC/Process \
	-I$(SRC_DIR)/uchardet \
	-I../../lexilla/include \
	-I../../scintilla/include

$(BUFFER_TARGET): $(BUFFER_SOURCES) $(BUFFER_HEADERS)
	$(CXX) $(BUFFER_CXXFLAGS) $(BUFFER_SOURCES) -o $@

.PHONY: t_buffer_run t_buffer_sanitize_run

t_buffer_run: $(BUFFER_TARGET)
	./$(BUFFER_TARGET)

$(BUFFER_TARGET)_asan: $(BUFFER_SOURCES) $(BUFFER_HEADERS)
	$(CXX) $(BUFFER_CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(BUFFER_SOURCES) -o $@

t_buffer_sanitize_run: $(BUFFER_TARGET)_asan
	./$(BUFFER_TARGET)_asan

all: $(BUFFER_TARGET)
test: t_buffer_run
sanitize: t_buffer_sanitize_run
clean: t_buffer_clean

.PHONY: t_buffer_clean
t_buffer_clean:
	rm -f $(BUFFER_TARGET) $(BUFFER_TARGET)_asan

# ---------------------------------------------------------------------------
# t_nppio — standalone harness for the portable path/filename helpers of
# PowerEditor/src/NppIO.cpp (the P1 seam adoption). Appended below the original
# rules; the original targets above are extended by extra prerequisites, not
# rewritten.
#
# The harness includes the REAL NppIO.cpp (not a copy), so its flags must
# match the measurement: -std=c++20 and -I platform/compat so that the
# #include <windows.h> inside NppIO.cpp resolves to the seam.
# ---------------------------------------------------------------------------
NPPIO_TARGET := t_nppio
# NppIO.cpp calls Common.cpp's portable file helpers (doesFileExist,
# pathRemoveFileSpec, expandEnv, GetLastErrorAsString, string2wstring, trim,
# stringToLower, stringReplace, ...), so the real Common.cpp is linked too
# (plus the npp_unicode primitives and sha-256 it needs), exactly like the
# t_common target above.
NPPIO_SOURCES := t_nppio.cpp \
	$(SRC_DIR)/MISC/Common/Common.cpp \
	$(SRC_DIR)/MISC/sha2/sha-256.cpp \
	$(PLATFORM_DIR)/npp_unicode.cpp
# NppIO.cpp itself is #included by t_nppio.cpp (like t_buffer.cpp does for
# Buffer.cpp), so it is a header dependency, not a source of its own:
# compiling it twice would give every Notepad_plus::... member two
# definitions.
NPPIO_HEADERS := $(SRC_DIR)/NppIO.cpp $(SRC_DIR)/ScintillaComponent/Buffer.h

# Include paths: the props-derived set the measurement uses (NppIO.cpp's Linux
# block pulls headers from ScintillaComponent/, MISC/..., and the seam;
# lexilla/include and scintilla/include for the Scintilla headers the chain
# includes). -O0: the harness links the real NppIO.cpp together with link
# doubles for its not-yet-ported class dependencies (see the t_nppio.cpp
# header comment); at -O2 GCC's interprocedural analysis sees through the
# doubles and rejects unreachable code paths the doubles never serve.
NPPIO_CXXFLAGS := -std=c++20 -O0 -Wall -Wextra -Werror \
	-I$(SRC_DIR)/platform/compat -I$(PLATFORM_DIR) -I$(SRC_DIR)/MISC/sha2 \
	-I$(SRC_DIR) \
	-I$(SRC_DIR)/MISC \
	-I$(SRC_DIR)/MISC/Common \
	-I$(SRC_DIR)/MISC/Exception \
	-I$(SRC_DIR)/MISC/PluginsManager \
	-I$(SRC_DIR)/MISC/Process \
	-I$(SRC_DIR)/MISC/RegExt \
	-I$(SRC_DIR)/MISC/hmac \
	-I$(SRC_DIR)/MISC/md5 \
	-I$(SRC_DIR)/MISC/sha1 \
	-I$(SRC_DIR)/MISC/sha512 \
	-I$(SRC_DIR)/ScintillaComponent \
	-I$(SRC_DIR)/WinControls \
	-I$(SRC_DIR)/WinControls/Preference \
	-I$(SRC_DIR)/WinControls/TrayIcon \
	-I$(SRC_DIR)/WinControls/OpenSaveFileDialog \
	-I$(SRC_DIR)/uchardet \
	-I$(SRC_DIR)/json \
	-I$(SRC_DIR)/pugixml \
	-I../../lexilla/include \
	-I../../scintilla/include

$(NPPIO_TARGET): $(NPPIO_SOURCES) $(NPPIO_HEADERS)
	$(CXX) $(NPPIO_CXXFLAGS) $(NPPIO_SOURCES) -o $@

.PHONY: t_nppio_run t_nppio_sanitize_run

t_nppio_run: $(NPPIO_TARGET)
	./$(NPPIO_TARGET)

$(NPPIO_TARGET)_asan: $(NPPIO_SOURCES) $(NPPIO_HEADERS)
	$(CXX) $(NPPIO_CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(NPPIO_SOURCES) -o $@

t_nppio_sanitize_run: $(NPPIO_TARGET)_asan
	./$(NPPIO_TARGET)_asan

all: $(NPPIO_TARGET)
test: t_nppio_run
sanitize: t_nppio_sanitize_run
clean: t_nppio_clean

.PHONY: t_nppio_clean
t_nppio_clean:
	rm -f $(NPPIO_TARGET) $(NPPIO_TARGET)_asan

# ---------------------------------------------------------------------------
# t_parameters — standalone harness for the portable helpers of
# PowerEditor/src/Parameters.{h,cpp} (the last module of the P1 exit set).
# Appended below the original rules; the original targets above are extended
# by extra prerequisites, not rewritten.
#
# The harness includes the REAL Parameters.cpp (not a copy), so its flags must
# match the measurement: -std=c++20 and -I platform/compat so that the
# #include <windows.h> inside Parameters.cpp resolves to the seam.
# ---------------------------------------------------------------------------
PARAMETERS_TARGET := t_parameters
# Parameters.cpp calls Common.cpp's portable file/string helpers
# (pathRemoveFileSpec, doesFileExist, string2wstring, purgeMenuItemString,
# getFileContent, ...) and the sha-256 implementation its Linux HMAC uses,
# so the real Common.cpp is linked too (plus the npp_unicode primitives it
# needs), exactly like the t_nppio target above.
PARAMETERS_SOURCES := t_parameters.cpp \
	$(SRC_DIR)/MISC/Common/Common.cpp \
	$(SRC_DIR)/MISC/sha2/sha-256.cpp \
	$(PLATFORM_DIR)/npp_unicode.cpp
# Parameters.cpp itself is #included by t_parameters.cpp (like t_nppio.cpp
# does for NppIO.cpp), so it is a header dependency, not a source of its own:
# compiling it twice would give every NppParameters::... member two
# definitions.
PARAMETERS_HEADERS := $(SRC_DIR)/Parameters.cpp $(SRC_DIR)/Parameters.h

# Include paths: the props-derived set the measurement uses (Parameters.cpp's
# Linux block pulls headers from MISC/, ScintillaComponent/ and the seam;
# lexilla/include and scintilla/include for the Scintilla headers the chain
# includes). -O0: the harness links the real Parameters.cpp together with
# link doubles for its not-yet-ported class dependencies (see the
# t_parameters.cpp header comment); at -O2 GCC's interprocedural analysis
# sees through the doubles and rejects unreachable code paths the doubles
# never serve.
PARAMETERS_CXXFLAGS := -std=c++20 -O0 -Wall -Wextra -Werror \
	-I$(SRC_DIR)/platform/compat -I$(PLATFORM_DIR) -I$(SRC_DIR)/MISC/sha2 \
	-I$(SRC_DIR) \
	-I$(SRC_DIR)/MISC \
	-I$(SRC_DIR)/MISC/Common \
	-I$(SRC_DIR)/MISC/Exception \
	-I$(SRC_DIR)/MISC/PluginsManager \
	-I$(SRC_DIR)/MISC/Process \
	-I$(SRC_DIR)/MISC/RegExt \
	-I$(SRC_DIR)/MISC/hmac \
	-I$(SRC_DIR)/MISC/md5 \
	-I$(SRC_DIR)/MISC/sha1 \
	-I$(SRC_DIR)/MISC/sha512 \
	-I$(SRC_DIR)/ScintillaComponent \
	-I$(SRC_DIR)/WinControls \
	-I$(SRC_DIR)/WinControls/Preference \
	-I$(SRC_DIR)/WinControls/TrayIcon \
	-I$(SRC_DIR)/WinControls/OpenSaveFileDialog \
	-I$(SRC_DIR)/uchardet \
	-I$(SRC_DIR)/json \
	-I$(SRC_DIR)/pugixml \
	-I../../lexilla/include \
	-I../../scintilla/include

# fontconfig carries the installed-font list of EnumFontFamiliesEx (the
# real portable implementation of setFontList; a standard desktop library).
PARAMETERS_LDLIBS := -lfontconfig

$(PARAMETERS_TARGET): $(PARAMETERS_SOURCES) $(PARAMETERS_HEADERS)
	$(CXX) $(PARAMETERS_CXXFLAGS) $(PARAMETERS_SOURCES) $(PARAMETERS_LDLIBS) -o $@

.PHONY: t_parameters_run t_parameters_sanitize_run

t_parameters_run: $(PARAMETERS_TARGET)
	./$(PARAMETERS_TARGET)

$(PARAMETERS_TARGET)_asan: $(PARAMETERS_SOURCES) $(PARAMETERS_HEADERS)
	$(CXX) $(PARAMETERS_CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(PARAMETERS_SOURCES) $(PARAMETERS_LDLIBS) -o $@

t_parameters_sanitize_run: $(PARAMETERS_TARGET)_asan
	./$(PARAMETERS_TARGET)_asan

all: $(PARAMETERS_TARGET)
test: t_parameters_run
sanitize: t_parameters_sanitize_run
clean: t_parameters_clean

.PHONY: t_parameters_clean
t_parameters_clean:
	rm -f $(PARAMETERS_TARGET) $(PARAMETERS_TARGET)_asan
