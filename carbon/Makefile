ifeq ($(OS),Windows_NT)
    EXE = .exe
    MKDIR = if not exist bin mkdir bin
    RM_DIR = if exist bin rmdir /s /q bin
    CXX ?= g++
else
    EXE =
    MKDIR = mkdir -p bin
    RM_DIR = rm -rf bin
    CXX ?= c++
endif

CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -I./include

TARGET = bin/carbon-runner$(EXE)

.PHONY: all test test-unit sanitize clean

all: $(TARGET)

$(TARGET): src/carbon_cli.cpp src/carbon_lexer.hpp src/carbon_parser.hpp src/carbon_runtime.hpp include/polyglot_bridge.h
	@$(MKDIR)
	$(CXX) $(CXXFLAGS) -o $(TARGET) src/carbon_cli.cpp

UNIT_TEST = bin/test-carbon$(EXE)

$(UNIT_TEST): tests/test_carbon.cpp src/carbon_lexer.hpp src/carbon_parser.hpp src/carbon_runtime.hpp include/polyglot_bridge.h
	@$(MKDIR)
	$(CXX) $(CXXFLAGS) -o $(UNIT_TEST) tests/test_carbon.cpp

test-unit: $(UNIT_TEST)
	./$(UNIT_TEST)

# Unit tests under AddressSanitizer + UBSan (clang or GCC).
sanitize:
	@$(MKDIR)
	$(CXX) -std=c++17 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -I./include -o bin/test-carbon-san$(EXE) tests/test_carbon.cpp
	./bin/test-carbon-san$(EXE)

test: $(TARGET) test-unit
	./$(TARGET) --file kernels/matrix_transform.carbon --run RunMatrixBenchmark --arg 1000

clean:
	@$(RM_DIR)
