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

.PHONY: all test sanitize clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

test: $(TARGET)
	./$(TARGET)

# The sanitizer build proves that the converter never reads or writes out of
# bounds, also for the ill-formed and truncated input cases.
sanitize: $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer $(SOURCES) -o $(TARGET)_asan
	./$(TARGET)_asan

clean:
	rm -f $(TARGET) $(TARGET)_asan
