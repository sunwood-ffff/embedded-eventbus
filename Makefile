CXX      ?= g++
CXXFLAGS := -std=c++17 -Wall -Wextra -O2
LDFLAGS  :=
SRC      := $(wildcard src/*.cpp)
OBJ      := $(patsubst src/%.cpp,build/%.o,$(SRC))
DEP      := $(OBJ:.o=.d)
BIN      := bin/eventbus

.PHONY: all run clean

all: $(BIN)

$(BIN): $(OBJ) | bin
	$(CXX) $(OBJ) -o $@ $(LDFLAGS)

build/%.o: src/%.cpp | build
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

bin build:
	mkdir -p $@

run: $(BIN)
	./$(BIN) --port 9000

clean:
	rm -rf build bin

-include $(DEP)
