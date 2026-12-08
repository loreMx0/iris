CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -D_XOPEN_SOURCE=700
TARGET  := retina
PREFIX  := $(HOME)/.local/bin

all: $(TARGET)

$(TARGET): src/retina.c
	$(CC) $(CFLAGS) src/retina.c -o $@

install: all
	mkdir -p $(PREFIX)
	install -m 755 $(TARGET) $(PREFIX)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install clean
