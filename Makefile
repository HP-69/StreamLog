# make          build the server, the CLI and the benchmark
# make test     build and run the unit tests
# make run      start the broker
# make bench    run the benchmark against a temporary broker
# make clean    remove all build output
#
# Example with a sanitizer: make test SANITIZE=thread

CXX      ?= c++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++23 -Wall -Wextra -pthread
CPPFLAGS += -Iinclude -MMD -MP
BUILD    := build

# Sanitizer builds get their own directory. Run `make clean` before switching
# from one sanitizer to another.
ifdef SANITIZE
  CXXFLAGS += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer -g
  BUILD    := build-sanitize
endif

# Every file in src/ except main.cpp is shared by all programs.
LIB_OBJS := $(patsubst src/%.cpp,$(BUILD)/src/%.o,$(filter-out src/main.cpp,$(wildcard src/*.cpp)))
PROGRAMS := $(BUILD)/streamlog-server $(BUILD)/streamlog-cli $(BUILD)/streamlog-bench

.PHONY: all test run bench clean
all: $(PROGRAMS)

$(BUILD)/streamlog-server: $(BUILD)/src/main.o $(LIB_OBJS)
$(BUILD)/streamlog-cli: $(BUILD)/cli/client.o $(LIB_OBJS)
$(BUILD)/streamlog-bench: $(BUILD)/cli/bench.o $(LIB_OBJS)

$(PROGRAMS) $(BUILD)/test_streamlog:
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

run: $(BUILD)/streamlog-server
	./$<

# --- Tests --------------------------------------------------------------------
# GoogleTest is downloaded once and checked against a fixed checksum.
GTEST_VERSION := 1.17.0
GTEST_SHA256  := 65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
GTEST_URL     := https://github.com/google/googletest/archive/refs/tags/v$(GTEST_VERSION).tar.gz
GTEST_DIR     := third_party/googletest-$(GTEST_VERSION)/googletest
GTEST_READY   := $(GTEST_DIR)/.ready

test: $(BUILD)/test_streamlog
	./$<

$(BUILD)/test_streamlog: $(BUILD)/tests/test_streamlog.o $(BUILD)/gtest.o $(LIB_OBJS)

$(BUILD)/tests/%.o: CPPFLAGS += -isystem $(GTEST_DIR)/include
$(BUILD)/tests/test_streamlog.o: | $(GTEST_READY)

$(BUILD)/gtest.o: $(GTEST_READY)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -w -isystem $(GTEST_DIR)/include -I$(GTEST_DIR) \
		-c $(GTEST_DIR)/src/gtest-all.cc -o $@

$(GTEST_READY):
	@mkdir -p third_party
	curl -fsSL $(GTEST_URL) -o third_party/googletest.tar.gz
	echo "$(GTEST_SHA256)  third_party/googletest.tar.gz" | shasum -a 256 -c -
	tar -xzf third_party/googletest.tar.gz -C third_party
	@touch $@

# --- Benchmark ----------------------------------------------------------------
BENCH_PORT ?= 19092
BENCH_ARGS ?=

# The broker writes to a temporary directory that is removed afterwards.
bench: $(BUILD)/streamlog-server $(BUILD)/streamlog-bench
	@dir=$$(mktemp -d); \
	$(BUILD)/streamlog-server --port $(BENCH_PORT) --data-dir "$$dir" & server=$$!; \
	trap 'kill $$server; wait $$server; rm -rf "$$dir"' EXIT; \
	sleep 1; \
	$(BUILD)/streamlog-bench --port $(BENCH_PORT) $(BENCH_ARGS)

clean:
	rm -rf build build-*

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
