CC=clang
BIN_DIR=bin
OBJ_DIR=obj
TARGET=$(BIN_DIR)/winjump
PREFIX?=$(HOME)/.local
SIGN_ID?=winjump-dev
BUNDLE_ID=com.user.winjump
ARCHS?=
SANITIZE?=address,undefined

WARN=-Wall -Wextra
ifdef WERROR
WARN+=-Werror -Wno-error=deprecated-declarations
endif

ifdef DEBUG
OPT=-O0 -g -fsanitize=$(SANITIZE) -fno-omit-frame-pointer
else
OPT=-O2
endif

ARCH_FLAGS=$(foreach a,$(ARCHS),-arch $(a))
VERSION?=$(shell [ -f CHANGELOG.md ] && scripts/changelog.sh version 2>/dev/null)
VERSION_FLAG=$(if $(VERSION),-DWINJUMP_VERSION='"$(VERSION)"')
CFLAGS=$(WARN) $(OPT) $(ARCH_FLAGS) $(VERSION_FLAG) -MMD -MP
OBJCFLAGS=$(CFLAGS) -fobjc-arc
LDFLAGS=$(OPT) $(ARCH_FLAGS)
FRAMEWORKS=-framework ApplicationServices -framework Carbon -framework Cocoa -framework Foundation

SRCS=src/main.c src/config.c src/ipc.c src/util.c
OBJC_SRCS=src/switcher.m src/hotkey.m src/daemon.m
OBJS=$(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SRCS)) $(patsubst src/%.m,$(OBJ_DIR)/%.o,$(OBJC_SRCS))

TEST_BIN=$(BIN_DIR)/test_config
TEST_OBJS=$(OBJ_DIR)/config.o $(OBJ_DIR)/util.o

all: $(TARGET)

$(BIN_DIR) $(OBJ_DIR):
	mkdir -p $@

$(OBJ_DIR)/%.o: src/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -MJ $(OBJ_DIR)/$*.json -c $< -o $@

$(OBJ_DIR)/%.o: src/%.m | $(OBJ_DIR)
	$(CC) $(OBJCFLAGS) -MJ $(OBJ_DIR)/$*.json -c $< -o $@

# Signing with a stable identity keeps the Accessibility grant across
# rebuilds; ad-hoc signatures change with every build.
$(TARGET): $(OBJS) | $(BIN_DIR)
	$(CC) $(LDFLAGS) $(OBJS) $(FRAMEWORKS) -o $@
	@if security find-identity -p codesigning 2>/dev/null | grep -q '"$(SIGN_ID)"'; then \
		codesign -f -s "$(SIGN_ID)" -i $(BUNDLE_ID) $@ 2>&1 | grep -v 'replacing existing signature' || true; \
	else \
		codesign -f -s - -i $(BUNDLE_ID) $@ 2>/dev/null; \
		echo "note: ad-hoc signed; run scripts/create-signing-cert.sh to keep Accessibility across rebuilds"; \
	fi

debug:
	$(MAKE) clean
	$(MAKE) DEBUG=1 SANITIZE=$(SANITIZE)

compile_commands.json: $(OBJS)
	@{ echo '['; cat $(OBJ_DIR)/*.json | sed '$$ s/,$$//'; echo ']'; } > $@

compdb: compile_commands.json

$(TEST_BIN): tests/test_config.c $(TEST_OBJS) | $(BIN_DIR)
	$(CC) $(CFLAGS) -Isrc tests/test_config.c $(TEST_OBJS) $(FRAMEWORKS) -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

universal:
	$(MAKE) clean
	$(MAKE) ARCHS="arm64 x86_64"

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR) compile_commands.json

install: $(TARGET)
	mkdir -p $(PREFIX)/bin
	rm -f $(PREFIX)/bin/winjump
	install -m 755 $(TARGET) $(PREFIX)/bin/winjump
	@echo ""
	@echo "Installed $(PREFIX)/bin/winjump."
	@echo ""

format:
	clang-format -i src/* tests/*

.PHONY: all debug compdb test universal clean install format

$(OBJ_DIR)/main.o: $(wildcard CHANGELOG.md)

-include $(OBJS:.o=.d)
