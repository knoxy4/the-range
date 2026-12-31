CXX ?= g++
BIN := build/test_ballistics

.PHONY: all build test js clean
all: test js

build: $(BIN)
$(BIN): test_ballistics.cpp reference_pbc.h ../../Source/TheRange/OverwatchBallistics.cpp ../../Source/TheRange/OverwatchBallistics.h $(wildcard shim/*.h shim/*/*.h)
	mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wno-unused -Ishim test_ballistics.cpp -o $(BIN)

test: $(BIN)
	./$(BIN)

js: $(BIN)
	node compare_js.js ./$(BIN)

clean:
	rm -rf build
