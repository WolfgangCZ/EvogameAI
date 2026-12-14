# Thin wrapper around CMake.
BUILD_DIR = build
CONFIG    = Release
N        ?= 3000

ifdef DEBUG
  CONFIG = Debug
endif

TARGET = $(BUILD_DIR)/$(CONFIG)/evo_sim.exe

.PHONY: all run bench clean reconfigure

all: $(TARGET)

$(BUILD_DIR)/CMakeCache.txt:
	cmake -B $(BUILD_DIR)

$(TARGET): $(BUILD_DIR)/CMakeCache.txt $(wildcard src/*.c include/*.h) CMakeLists.txt
	cmake --build $(BUILD_DIR) --config $(CONFIG)

run: all
	./$(TARGET)

# Headless benchmark, e.g. `make bench N=50000`
bench: all
	./$(TARGET) --bench $(N)

reconfigure:
	rm -rf $(BUILD_DIR)
	cmake -B $(BUILD_DIR)

clean:
	cmake --build $(BUILD_DIR) --target clean 2>/dev/null || rm -rf $(BUILD_DIR)
