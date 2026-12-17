# BallFarm Makefile.  Just type:  make
#
# SFML_DIR  = where SFML 3 is installed (the folder that contains include/ and lib/)
# Example:   make SFML_DIR=/opt/sfml
SFML_DIR ?= $(HOME)/.local
CXX      ?= g++

CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Wall -Wextra -Wno-unused-parameter -MMD -MP
CPPFLAGS += -I$(SFML_DIR)/include -Ivendor -I/usr/include/freetype2 \
            -DSFML_STATIC -DIMGUI_USER_CONFIG='"imconfig-SFML.h"'

# Static SFML needs its own dependencies. If linking complains about a missing
# library, add it to EXTRA_LIBS (e.g. EXTRA_LIBS=-lharfbuzz for SFML 3.1).
LIBS = -L$(SFML_DIR)/lib \
       -lsfml-graphics-s -lsfml-window-s -lsfml-audio-s -lsfml-system-s \
       -lX11 -lXrandr -lXi -lXcursor -ludev -lGL \
       -lfreetype -lpng -lz -lFLAC -lvorbisfile -lvorbisenc -lvorbis -logg \
       -lpthread -ldl $(EXTRA_LIBS)

VENDOR  := $(wildcard vendor/*.cpp) vendor/misc/cpp/imgui_stdlib.cpp
OBJS    := build/main.o $(patsubst vendor/%.cpp,build/vendor/%.o,$(VENDOR))
TARGET  := ballfarm

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LIBS)

build/main.o: main.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

build/vendor/%.o: vendor/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) -O2 -std=c++17 -MMD -MP -w -c $< -o $@

clean:
	rm -rf build $(TARGET)

-include $(OBJS:.o=.d)
.PHONY: all clean
