SFML_DIR = /home/ali-sher/.local
CXXFLAGS = -std=c++17 -DSFML_STATIC -I$(SFML_DIR)/include -I/usr/include/freetype2 -I/usr/include/libpng16
LDFLAGS  = -L$(SFML_DIR)/lib
LIBS     = -lsfml-graphics-s -lsfml-window-s -lsfml-audio-s -lsfml-system-s \
           -lX11 -lXrandr -lXi -lXcursor -ludev -lGL -lfreetype -lpng \
           -lFLAC -lvorbisfile -lvorbis -lvorbisenc -logg -lpthread -ldl

compile:
	g++ $(CXXFLAGS) main.cpp -o app $(LDFLAGS) $(LIBS)

run:
	./app

all:
	$(MAKE) compile && $(MAKE) run
