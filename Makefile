CC := gcc
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror

SRCS := src/main.c src/net.c

ifeq ($(OS),Windows_NT)
    TARGET := crossmouse.exe
    SRCS += src/platform_win.c
    LDFLAGS := -lws2_32 -luser32
else
    UNAME_S := $(shell uname -s)
    TARGET := crossmouse
    ifeq ($(UNAME_S),Darwin)
        CC := clang
        SRCS += src/platform_mac.c
        LDFLAGS := -framework ApplicationServices -lpthread
    endif
endif

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS)

clean:
	rm -f crossmouse crossmouse.exe
