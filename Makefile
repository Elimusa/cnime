CXX ?= g++
PKG_CFLAGS := $(shell pkg-config --cflags ibus-1.0 glib-2.0 gio-2.0)
PKG_LIBS := $(shell pkg-config --libs ibus-1.0 glib-2.0 gio-2.0)
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS := $(shell pkg-config --libs gtk+-3.0)
BZ2_LIBS := -lbz2
SQLITE_LIBS := -lsqlite3

CXXFLAGS += -std=c++17 -O2 -Wall -Wextra -Isrc $(PKG_CFLAGS)
CPPFLAGS += -DCNIME_SETUP_BIN='"$(CURDIR)/build/cnime-setup"' -DCNIME_ICON_DIR='"$(CURDIR)/icons"'
LDLIBS += $(PKG_LIBS) $(SQLITE_LIBS)

ENGINE_SOURCES := $(filter-out src/setup/% src/tools/%,$(wildcard src/*.cpp src/*/*.cpp))
ENGINE_TARGET := build/cnime-engine
SETUP_TARGET := build/cnime-setup
IMPORT_TARGET := build/import_dict
COMPILE_TARGET := build/compile_lexicon
LEXICON := build/lexicon.db

all: $(ENGINE_TARGET) $(SETUP_TARGET)

$(ENGINE_TARGET): $(ENGINE_SOURCES) $(wildcard src/*.h src/*/*.h)
	@mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ $(ENGINE_SOURCES) $(LDLIBS)

$(SETUP_TARGET): src/setup/setup.cpp src/pinyin/lexicon.cpp src/pinyin/lexicon.h
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Isrc $(GTK_CFLAGS) -o $@ \
	    src/setup/setup.cpp src/pinyin/lexicon.cpp $(GTK_LIBS) $(SQLITE_LIBS)

$(IMPORT_TARGET): src/tools/import_dict.cpp
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -o $@ $< $(SQLITE_LIBS) $(BZ2_LIBS)

$(COMPILE_TARGET): src/tools/compile_lexicon.cpp
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -o $@ $< $(SQLITE_LIBS)

import_dict: $(IMPORT_TARGET)
compile_lexicon: $(COMPILE_TARGET)

# 从仓库中的纯文本 YAML 词库编译 SQLite 数据库
lexicon: $(COMPILE_TARGET)
	./$(COMPILE_TARGET) $(LEXICON) .

clean:
	rm -rf build

.PHONY: all clean lexicon import_dict compile_lexicon
