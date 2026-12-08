CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -D_XOPEN_SOURCE=700 -pthread $(shell pkg-config --cflags mpv libcurl)
LDFLAGS := -pthread $(shell pkg-config --libs mpv libcurl) -lm
TARGET  := sclera
PREFIX  := $(HOME)/.local/bin
SRCS    := src/main.c src/theme.c src/audio.c src/library.c src/cover.c src/ui.c
OBJS    := $(SRCS:.c=.o)

all: $(TARGET) sclera-fx

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

src/%.o: src/%.c src/sclera.h
	$(CC) $(CFLAGS) -c $< -o $@

sclera-fx: fx/main.go fx/go.mod
	cd fx && go build -ldflags="-s -w" -o ../sclera-fx .

install: all
	mkdir -p $(PREFIX)
	install -m 755 $(TARGET) $(PREFIX)/$(TARGET)
	install -m 755 sclera-fx $(PREFIX)/sclera-fx

clean:
	rm -f $(OBJS) $(TARGET) sclera-fx

.PHONY: all install clean
