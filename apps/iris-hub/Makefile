CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -D_XOPEN_SOURCE=700
TARGET  := iris-hub
PREFIX  := $(HOME)/.local/bin

all: $(TARGET)

$(TARGET): src/iris-hub.c
	$(CC) $(CFLAGS) src/iris-hub.c -o $@

install: all
	mkdir -p $(PREFIX)
	install -m 755 $(TARGET) $(PREFIX)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install clean
