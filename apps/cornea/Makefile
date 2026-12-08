CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -D_XOPEN_SOURCE=700
LDFLAGS := -lm
TARGET  := cornea
PREFIX  := $(HOME)/.local/bin

all: $(TARGET)

$(TARGET): src/cornea.c
	$(CC) $(CFLAGS) src/cornea.c -o $@ $(LDFLAGS)

install: all
	mkdir -p $(PREFIX)
	install -m 755 $(TARGET) $(PREFIX)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install clean
