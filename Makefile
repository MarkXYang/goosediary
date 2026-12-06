GOOSE      ?= /home/mark/code/goose/build/goose
CC         ?= cc
CFLAGS     ?= -O2 -Wall -Wextra
SQLITE_FLAGS := -O2 -DSQLITE_ENABLE_FTS5 -DSQLITE_THREADSAFE=1

BUILD_DIR  := build
TARGET     := $(BUILD_DIR)/goosediary

SQLITE_SRC := third_party/sqlite/sqlite3.c
SQLITE_OBJ := $(BUILD_DIR)/sqlite3.o
SHIM_SRC   := core/c_shims/diary_shim.c
SHIM_OBJ   := $(BUILD_DIR)/diary_shim.o
RT_SRC     := $(BUILD_DIR)/goose_runtime.c
RT_OBJ     := $(BUILD_DIR)/goose_runtime.o
APP_C      := $(BUILD_DIR)/goosediary.c

GOOSE_SRCS := main.goose core/diary.goose cli/app.goose

.PHONY: all clean test

all: $(TARGET)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(SQLITE_OBJ): $(SQLITE_SRC) | $(BUILD_DIR)
	$(CC) $(SQLITE_FLAGS) -c $< -o $@

$(SHIM_OBJ): $(SHIM_SRC) core/c_shims/diary_shim.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(RT_SRC): $(GOOSE) | $(BUILD_DIR)
	$(GOOSE) --emit-runtime $@

$(RT_OBJ): $(RT_SRC) | $(BUILD_DIR)
	$(CC) -O2 -c $< -o $@

$(APP_C): $(GOOSE_SRCS) core/c_shims/diary_shim.h | $(BUILD_DIR)
	$(GOOSE) --include $(CURDIR)/core/c_shims/diary_shim.h -o $@ main.goose

$(TARGET): $(APP_C) $(RT_OBJ) $(SHIM_OBJ) $(SQLITE_OBJ)
	$(CC) -O2 $(APP_C) $(RT_OBJ) $(SHIM_OBJ) $(SQLITE_OBJ) -o $@ -lm -pthread -ldl

clean:
	rm -rf $(BUILD_DIR)

test: $(TARGET)
	@bash tests/run_tests.sh
	@bash tests/test_sync.sh
