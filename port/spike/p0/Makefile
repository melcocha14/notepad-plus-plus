# P0 feasibility spike: vendored Scintilla (GTK3) + Lexilla + Notepad++ styling pipeline.
#
#   make            build the spike (builds the vendored libraries first if they are absent)
#   make self-test  run the P0 assertions
#   make run        open the sample in a GTK window
#
# The vendored trees carry two small portability patches (see port/patches/README.md);
# only their (gitignored) build outputs are produced here.
#
# NOTE: this is a GNU Makefile, not a shell script. The shellcheck directive below tells
# the linter to leave make's "VAR += ..." idiom and the intentionally unquoted word
# splitting of the compiler command lines alone.
# shellcheck disable=SC2285,SC2068

SCINTILLA_DIR ?= ../../../scintilla
LEXILLA_DIR ?= ../../../lexilla
NPP_SRC ?= ../../../PowerEditor/src

CXX ?= g++
PKG_CONFIG ?= pkg-config

GTK_CFLAGS := $(shell $(PKG_CONFIG) --cflags gtk+-3.0)
GTK_LIBS := $(shell $(PKG_CONFIG) --libs gtk+-3.0)

SCINTILLA_LIB_DIR := $(abspath $(SCINTILLA_DIR))/bin
LEXILLA_LIB_DIR := $(abspath $(LEXILLA_DIR))/bin
SCINTILLA_LIB := $(SCINTILLA_LIB_DIR)/libscintilla.so
LEXILLA_LIB := $(LEXILLA_LIB_DIR)/liblexilla.so

TARGET := npp_spike
OBJS := main.o npp_styles.o pugixml.o

# -DGTK is mandatory: scintilla/include/ScintillaWidget.h is guarded by "#if defined(GTK)".
CXXFLAGS += -std=c++20 -O2 -Wall -Wextra -DGTK $(GTK_CFLAGS) \
	-I$(SCINTILLA_DIR)/include -I$(LEXILLA_DIR)/include -I$(NPP_SRC)/pugixml \
	-DNPP_STYLERS_XML=\"$(abspath $(NPP_SRC))/stylers.model.xml\" \
	-DNPP_LANGS_XML=\"$(abspath $(NPP_SRC))/langs.model.xml\"

# rpath so the binary finds the freshly built libraries when it is run from the tree
LDFLAGS += -L$(SCINTILLA_LIB_DIR) -L$(LEXILLA_LIB_DIR) \
	-Wl,-rpath,$(SCINTILLA_LIB_DIR) -Wl,-rpath,$(LEXILLA_LIB_DIR)
LDLIBS += $(GTK_LIBS) -lscintilla -llexilla

.PHONY: all deps self-test run clean

all: $(TARGET)

$(TARGET): $(OBJS) deps
	$(CXX) $(OBJS) -o $@ $(LDFLAGS) $(LDLIBS)

main.o: main.cpp npp_styles.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

npp_styles.o: npp_styles.cpp npp_styles.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

# the vendored pugixml is compiled into the spike binary
pugixml.o: $(NPP_SRC)/pugixml/pugixml.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

deps: $(SCINTILLA_LIB) $(LEXILLA_LIB)

# The vendored Lexilla now builds on Linux as it stands: the two portability defects
# (missing <stdint.h> in Sci_Position.h, <windows.h> in LexUser.cxx) are fixed in the
# vendored trees and documented in port/patches/README.md. No extra flag, no extra
# include path, no compatibility shim.
$(LEXILLA_LIB):
	@echo ">> building Lexilla"
	$(MAKE) -C $(LEXILLA_DIR)/src

$(SCINTILLA_LIB):
	@echo ">> building Scintilla GTK3"
	$(MAKE) -C $(SCINTILLA_DIR)/gtk GTK3=1

self-test: $(TARGET)
	./$(TARGET) --self-test

run: $(TARGET)
	./$(TARGET) sample.cpp

clean:
	rm -f $(OBJS) $(TARGET)
