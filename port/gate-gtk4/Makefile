# shellcheck shell=make
#
# GTK4 gate for the native Linux port of Notepad++.
#
# The tree ships only the GTK3 Scintilla backend (scintilla/gtk), so the GTK4 backend is
# taken from an external port and built in /tmp.  Nothing outside port/gate-gtk4/ is
# written to; the Notepad++ tree is only ever read.
#
#   make backend      clone + build the GTK4 Scintilla backend in /tmp
#   make lexilla      build the Lexilla lexer library in /tmp
#   make              build the gate program
#   make checks       run checks 1..9 in a realised GTK4 window
#   make bigfile      write the ~1 GB test file in /tmp
#   make large        run check 10 (load the ~1 GB file)
#   make all-checks   checks + bigfile + large
#   make clean        remove the build directory (in /tmp only)
#
# Backend under test: https://github.com/bugaevc/scintilla, branch "gtk4",
#                     commit 3ba9b8f09851b60180ce57ee908c6eb57c751368

GATE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
NPP_ROOT ?= $(abspath $(GATE_DIR)../..)

# Third-party sources and builds live in /tmp.
WORK_DIR ?= /tmp/gtk4-gate
SCINTILLA_PORT ?= $(WORK_DIR)/scintilla-bugaevc
LEXILLA_DIR ?= $(WORK_DIR)/lexilla-560
BUILD_DIR ?= $(WORK_DIR)/gate-build
BIG_FILE ?= $(WORK_DIR)/big-1gb.txt

SCINTILLA_REPO ?= https://github.com/bugaevc/scintilla
SCINTILLA_BRANCH ?= gtk4
SCINTILLA_COMMIT ?= 3ba9b8f09851b60180ce57ee908c6eb57c751368

CXX ?= g++
PKG_CONFIG ?= pkg-config

GTK_CFLAGS := $(shell $(PKG_CONFIG) --cflags gtk4)
GTK_LIBS := $(shell $(PKG_CONFIG) --libs gtk4)

SCINTILLA_LIB_DIR := $(SCINTILLA_PORT)/bin
LEXILLA_LIB_DIR := $(LEXILLA_DIR)/bin

TARGET := $(BUILD_DIR)/gtk4_gate
OBJS := $(BUILD_DIR)/main.o

# -include cstdint is mandatory: scintilla/include/Sci_Position.h uses intptr_t without
# including <cstdint> (the same defect the GTK3 spike works around).
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -include cstdint $(GTK_CFLAGS) -I$(SCINTILLA_PORT)/gtk4 -I$(SCINTILLA_PORT)/include -I$(NPP_ROOT)/lexilla/include -DNPP_SRC=\"$(NPP_ROOT)/PowerEditor/src\" -DNPP_STYLERS_XML=\"$(NPP_ROOT)/PowerEditor/src/stylers.model.xml\" -DNPP_LANGS_XML=\"$(NPP_ROOT)/PowerEditor/src/langs.model.xml\"

LDFLAGS := -L$(SCINTILLA_LIB_DIR) -L$(LEXILLA_LIB_DIR) -Wl,-rpath,$(SCINTILLA_LIB_DIR) -Wl,-rpath,$(LEXILLA_LIB_DIR)
LDLIBS := $(GTK_LIBS) -lscintilla -llexilla

.PHONY: all backend lexilla checks bigfile large all-checks clean

all: $(TARGET)

# --- third-party: GTK4 Scintilla backend -----------------------------------
# The clone is a file target: make only runs the recipe when the repository is absent.
$(SCINTILLA_PORT)/.git:
	mkdir -p $(WORK_DIR)
	git clone --branch $(SCINTILLA_BRANCH) $(SCINTILLA_REPO) $(SCINTILLA_PORT)

backend: $(SCINTILLA_PORT)/.git
	cd $(SCINTILLA_PORT) && git fetch --all --tags && git checkout $(SCINTILLA_COMMIT)
	$(MAKE) -C $(SCINTILLA_PORT)/gtk4 shared
	ls -la $(SCINTILLA_LIB_DIR)/libscintilla.so

# --- third-party: Lexilla --------------------------------------------------
# Lexilla 5.6.0 (the version vendored by Notepad++) needs the Scintilla 5.7.0 headers of
# this tree: LexSearchResult.cxx uses SearchResultMarkings, which only exists from
# Scintilla 5.7.0 on.  The vendored tree itself is never modified: it is copied to /tmp
# and built there.
$(LEXILLA_DIR)/src/makefile:
	mkdir -p $(LEXILLA_DIR)
	cp -a $(NPP_ROOT)/lexilla/. $(LEXILLA_DIR)/
	$(MAKE) -C $(LEXILLA_DIR)/src clean

lexilla: $(LEXILLA_DIR)/src/makefile
	$(MAKE) -C $(LEXILLA_DIR)/src SCINTILLA_INCLUDE=$(NPP_ROOT)/scintilla/include CXXFLAGS="-include cstdint -I $(GATE_DIR)compat"
	ls -la $(LEXILLA_LIB_DIR)/liblexilla.so

# --- the gate program ------------------------------------------------------
$(TARGET): $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS) $(LDLIBS)

$(BUILD_DIR)/main.o: main.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# --- running ---------------------------------------------------------------
checks: $(TARGET)
	@timeout 180 $(TARGET) --checks; echo "exit=$$?"

bigfile: $(TARGET)
	@mkdir -p $(WORK_DIR)
	timeout 600 $(TARGET) --make-big-file $(BIG_FILE) 1000000000

large: $(TARGET)
	@timeout 900 $(TARGET) --large-file $(BIG_FILE); echo "exit=$$?"

all-checks: checks bigfile large

clean:
	rm -rf $(BUILD_DIR)
