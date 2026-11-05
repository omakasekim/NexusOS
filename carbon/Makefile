ifeq ($(OS),Windows_NT)
    EXE = .exe
    MKDIR = if not exist bin mkdir bin
    RM_DIR = if exist bin rmdir /s /q bin
    CXX ?= g++
else
    EXE =
    MKDIR = mkdir -p bin
    RM_DIR = rm -rf bin
    CXX ?= clang++
endif

CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -I./include

TARGET = bin/carbon-runner$(EXE)

all: $(TARGET)

$(TARGET): src/carbon_cli.cpp src/carbon_lexer.hpp src/carbon_parser.hpp src/carbon_runtime.hpp include/polyglot_bridge.h
	@$(MKDIR)
	$(CXX) $(CXXFLAGS) -o $(TARGET) src/carbon_cli.cpp

test: $(TARGET)
	./$(TARGET) --file kernels/matrix_transform.carbon --run RunMatrixBenchmark --arg 1000

clean:
	@$(RM_DIR)
