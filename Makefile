CC=clang
CFLAGS=-Wall -Wextra -O2
OBJCFLAGS=-Wall -Wextra -O2 -fobjc-arc
FRAMEWORKS=-framework ApplicationServices -framework Cocoa -framework Security -framework Foundation
BIN_DIR=bin
OBJ_DIR=obj
TARGET=$(BIN_DIR)/winjump
SRCS=src/main.c src/config.c src/hotkey.c src/ipc.c src/util.c
OBJC_SRCS=src/switcher.m
OBJS=$(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SRCS)) $(patsubst src/%.m,$(OBJ_DIR)/%.o,$(OBJC_SRCS))

all: clean $(TARGET) install

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

$(OBJ_DIR)/%.o: src/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: src/%.m | $(OBJ_DIR)
	$(CC) $(OBJCFLAGS) -c $< -o $@

$(TARGET): $(BIN_DIR) $(OBJS)
	$(CC) $(OBJS) $(FRAMEWORKS) -o $(TARGET)

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

install: $(TARGET)
	sudo cp $(TARGET) /usr/local/bin/
	@echo ""
	@echo "Binary updated. Run 'winjump trust' to re-grant accessibility."
	@echo ""

.PHONY: all clean install
