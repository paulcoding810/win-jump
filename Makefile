CC=clang
CFLAGS=-Wall -Wextra -O2 -MMD -MP
OBJCFLAGS=-Wall -Wextra -O2 -fobjc-arc -MMD -MP
FRAMEWORKS=-framework ApplicationServices -framework Cocoa -framework Security -framework Foundation
BIN_DIR=bin
OBJ_DIR=obj
TARGET=$(BIN_DIR)/winjump
PREFIX?=$(HOME)/.local
SRCS=src/main.c src/config.c src/hotkey.c src/ipc.c src/util.c
OBJC_SRCS=src/switcher.m
OBJS=$(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SRCS)) $(patsubst src/%.m,$(OBJ_DIR)/%.o,$(OBJC_SRCS))

all: $(TARGET)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

$(OBJ_DIR)/%.o: src/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: src/%.m | $(OBJ_DIR)
	$(CC) $(OBJCFLAGS) -c $< -o $@

$(TARGET): $(OBJS) | $(BIN_DIR)
	$(CC) $(OBJS) $(FRAMEWORKS) -o $(TARGET)

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

install: $(TARGET)
	mkdir -p $(PREFIX)/bin
	rm -f $(PREFIX)/bin/winjump
	install -m 755 $(TARGET) $(PREFIX)/bin/winjump
	@echo ""
	@echo "Binary updated. Run 'winjump trust' to re-grant accessibility."
	@echo ""

format:
	clang-format -i src/* 

.PHONY: all clean install format

-include $(OBJS:.o=.d)
