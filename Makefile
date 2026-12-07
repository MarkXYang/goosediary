GOOSE      ?= /home/mark/code/goose/build/goose
ZC         ?= /home/mark/code/Zen-C/zc
CC         ?= cc
CFLAGS     ?= -O2 -Wall -Wextra
SQLITE_FLAGS := -O2 -DSQLITE_ENABLE_FTS5 -DSQLITE_THREADSAFE=1

BUILD_DIR  := build
TARGET     := $(BUILD_DIR)/goosediary
GUI_TARGET := $(BUILD_DIR)/goosediary-gui

SQLITE_SRC := third_party/sqlite/sqlite3.c
SQLITE_OBJ := $(BUILD_DIR)/sqlite3.o
SHIM_SRC   := core/c_shims/diary_shim.c
SHIM_OBJ   := $(BUILD_DIR)/diary_shim.o
CRYPTO_ZC  := core/c_shims/diary_crypto.zc
CRYPTO_C   := $(BUILD_DIR)/diary_crypto.c
CRYPTO_OBJ := $(BUILD_DIR)/diary_crypto.o
RT_SRC     := $(BUILD_DIR)/goose_runtime.c
RT_OBJ     := $(BUILD_DIR)/goose_runtime.o
APP_C      := $(BUILD_DIR)/goosediary.c
GUI_C      := $(BUILD_DIR)/goosediary_gui.c
GUI_H      := $(BUILD_DIR)/goosediary_gui.h
GUI_HOST_O := $(BUILD_DIR)/gtk_host.o

GOOSE_SRCS := main.goose core/diary.goose cli/app.goose
GUI_SRCS   := gui_main.goose core/diary.goose desktop-gui/gtk_glue.h

GTK_CFLAGS = $(shell pkg-config --cflags gtk4)
GTK_LIBS   = $(shell pkg-config --libs gtk4)

.PHONY: all gui clean test

all: $(TARGET)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(SQLITE_OBJ): $(SQLITE_SRC) | $(BUILD_DIR)
	$(CC) $(SQLITE_FLAGS) -c $< -o $@

$(SHIM_OBJ): $(SHIM_SRC) core/c_shims/diary_shim.h core/c_shims/diary_crypto.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(CRYPTO_C): $(CRYPTO_ZC) core/c_shims/diary_crypto.h | $(BUILD_DIR)
	$(ZC) transpile $< -o $@

$(CRYPTO_OBJ): $(CRYPTO_C) | $(BUILD_DIR)
	$(CC) -O2 -c $< -o $@

$(RT_SRC): $(GOOSE) | $(BUILD_DIR)
	$(GOOSE) --emit-runtime $@

$(RT_OBJ): $(RT_SRC) | $(BUILD_DIR)
	$(CC) -O2 -c $< -o $@

$(APP_C): $(GOOSE_SRCS) core/c_shims/diary_shim.h | $(BUILD_DIR)
	$(GOOSE) --include $(CURDIR)/core/c_shims/diary_shim.h -o $@ main.goose

$(TARGET): $(APP_C) $(RT_OBJ) $(SHIM_OBJ) $(CRYPTO_OBJ) $(SQLITE_OBJ)
	$(CC) -O2 $(APP_C) $(RT_OBJ) $(SHIM_OBJ) $(CRYPTO_OBJ) $(SQLITE_OBJ) -o $@ -lm -pthread -ldl

gui: $(GUI_TARGET)

$(GUI_C) $(GUI_H): $(GUI_SRCS) core/c_shims/diary_shim.h | $(BUILD_DIR)
	$(GOOSE) --include $(CURDIR)/core/c_shims/diary_shim.h --include $(CURDIR)/desktop-gui/gtk_glue.h --header $(GUI_H) -o $(GUI_C) gui_main.goose

$(GUI_HOST_O): desktop-gui/gtk_host.c $(GUI_H) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) -c $< -o $@

$(GUI_TARGET): $(GUI_C) $(GUI_HOST_O) $(RT_OBJ) $(SHIM_OBJ) $(CRYPTO_OBJ) $(SQLITE_OBJ)
	$(CC) -O2 $(GUI_C) $(GUI_HOST_O) $(RT_OBJ) $(SHIM_OBJ) $(CRYPTO_OBJ) $(SQLITE_OBJ) -o $@ $(GTK_LIBS) -lm -pthread -ldl

clean:
	rm -rf $(BUILD_DIR)

test: $(TARGET)
	@bash tests/run_tests.sh
	@bash tests/test_sync.sh
	@bash tests/test_e2ee.sh
