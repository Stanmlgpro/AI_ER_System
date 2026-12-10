CXX = g++
BASE_FLAGS = -std=c++17 -Wall -Wextra -Inlohmann -MMD -MP
CXXFLAGS = $(BASE_FLAGS) -O3

TARGET = run
BUILD_DIR = build

SRCS = $(wildcard *.cpp)
OBJS = $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(SRCS))
DEPS = $(OBJS:.o=.d)

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(TARGET): $(OBJS) | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $^

$(BUILD_DIR)/%.o: %.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(DEPS)

debug:
	$(MAKE) clean
	$(MAKE) CXXFLAGS="$(BASE_FLAGS) -g -O1" TARGET="run_debug" BUILD_DIR="build_debug" all

clean:
	rm -rf run run_debug build build_debug

.PHONY: all clean debug