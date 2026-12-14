CXX      := g++
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Isrc $(shell pkg-config --cflags sdl2 SDL2_mixer SDL2_ttf SDL2_image gl)
LDFLAGS  := $(shell pkg-config --libs sdl2 SDL2_mixer SDL2_ttf SDL2_image gl)

SRCS := $(shell find src -name '*.cpp')
HDRS := $(shell find src -name '*.hpp')

app: $(SRCS) $(HDRS)
	$(CXX) $(CXXFLAGS) $(SRCS) -o $@ $(LDFLAGS)

run: app
	./app

clean:
	rm -f app

.PHONY: run clean
