CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -D_POSIX_C_SOURCE=200809L -pthread $(shell pkg-config --cflags gtk+-3.0 gtk-layer-shell-0 cairo pangocairo gdk-pixbuf-2.0)
LDFLAGS := -pthread $(shell pkg-config --libs gtk+-3.0 gtk-layer-shell-0 cairo pangocairo gdk-pixbuf-2.0) -lm
TARGET  := iris-wallfan
PREFIX  := $(HOME)/.local/bin

all: $(TARGET)

$(TARGET): src/main.c
	$(CC) $(CFLAGS) src/main.c -o $@ $(LDFLAGS)

install: all
	mkdir -p $(PREFIX)
	install -m 755 $(TARGET) $(PREFIX)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install clean
