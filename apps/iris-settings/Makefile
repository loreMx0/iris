CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 $(shell pkg-config --cflags gtk4)
LDFLAGS := $(shell pkg-config --libs gtk4) -lm
TARGET  := iris-settings
PREFIX  := $(HOME)/.local/bin
SRCS    := src/main.c src/util.c src/theme.c src/pages.c
OBJS    := $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

src/%.o: src/%.c src/util.h src/theme.h src/pages.h
	$(CC) $(CFLAGS) -c $< -o $@

install: $(TARGET)
	mkdir -p $(PREFIX)
	install -m 755 $(TARGET) $(PREFIX)/$(TARGET)

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all install clean
