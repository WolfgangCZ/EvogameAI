# Thin wrapper around CMake (GNU make; on Windows/MinGW run `mingw32-make`).
# Single-config generators: Release in build/, Debug in build-debug/.
CONFIG    = Release
BUILD_DIR = build
ARGS     ?=

ifdef DEBUG
  CONFIG    = Debug
  BUILD_DIR = build-debug
endif

ifeq ($(OS),Windows_NT)
  GENERATOR = -G "MinGW Makefiles" -DCMAKE_C_COMPILER=gcc
  EXE       = .exe
endif

TARGET    = $(BUILD_DIR)/$(CONFIG)/evo_sim$(EXE)
CONFIGURE = cmake -B $(BUILD_DIR) $(GENERATOR) -DCMAKE_BUILD_TYPE=$(CONFIG)

.PHONY: all run bench clean reconfigure

all: $(TARGET)

$(BUILD_DIR)/CMakeCache.txt:
	$(CONFIGURE)

$(TARGET): $(BUILD_DIR)/CMakeCache.txt $(wildcard src/*.c include/*.h) CMakeLists.txt
	cmake --build $(BUILD_DIR) --parallel

run: all
	./$(TARGET)

# Headless benchmark, e.g. `make bench ARGS="--warmup 30000 --set copy=8"`
bench: all
	./$(TARGET) --bench $(ARGS)

reconfigure:
	cmake -E rm -rf $(BUILD_DIR)
	$(CONFIGURE)

clean:
	cmake -E rm -rf $(BUILD_DIR)
