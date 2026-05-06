CC=clang
CFLAGS=-Wall -Wextra -O2
OBJCFLAGS=-Wall -Wextra -O2 -fobjc-arc
FRAMEWORKS=-framework ApplicationServices -framework Cocoa -framework Security -framework Foundation
TARGET=winjump
SRCS=src/main.c src/config.c src/hotkey.c src/ipc.c src/util.c
OBJC_SRCS=src/switcher.m
OBJS=$(SRCS:.c=.o) $(OBJC_SRCS:.m=.o)

all: clean $(TARGET) install

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

src/%.o: src/%.m
	$(CC) $(OBJCFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(CC) $(OBJS) $(FRAMEWORKS) -o $(TARGET)

clean:
	rm -f $(OBJS) $(TARGET)

install: $(TARGET)
	sudo cp $(TARGET) /usr/local/bin/
	@echo ""
	@echo "Binary updated. Run 'winjump trust' to re-grant accessibility."
	@echo ""

.PHONY: all clean install
