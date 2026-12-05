CC := gcc
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror

SRCS := src/main.c src/app.c src/net.c

ifeq ($(OS),Windows_NT)
    TARGET := crossmouse.exe
    SRCS += src/platform_win.c src/ui_win.c
    LDFLAGS := -lws2_32 -luser32 -lshell32
else
    UNAME_S := $(shell uname -s)
    TARGET := crossmouse
    ifeq ($(UNAME_S),Darwin)
        CC := clang
        CFLAGS += -fobjc-arc
        SRCS += src/platform_mac.c src/ui_mac.m
        LDFLAGS := -framework ApplicationServices -framework Cocoa -lpthread
    endif
endif

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS)

app: $(TARGET)
	mkdir -p CrossMouse.app/Contents/MacOS CrossMouse.app/Contents/Resources
	cp $(TARGET) CrossMouse.app/Contents/MacOS/crossmouse
	cp assets/icon.svg CrossMouse.app/Contents/Resources/icon.svg
	printf '%s\n' \
	  '<?xml version="1.0" encoding="UTF-8"?>' \
	  '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
	  '<plist version="1.0">' \
	  '<dict>' \
	  '  <key>CFBundleName</key><string>CrossMouse</string>' \
	  '  <key>CFBundleDisplayName</key><string>CrossMouse</string>' \
	  '  <key>CFBundleIdentifier</key><string>com.crossmouse.app</string>' \
	  '  <key>CFBundleVersion</key><string>1.0</string>' \
	  '  <key>CFBundleShortVersionString</key><string>1.0</string>' \
	  '  <key>CFBundleExecutable</key><string>crossmouse</string>' \
	  '  <key>CFBundlePackageType</key><string>APPL</string>' \
	  '  <key>LSUIElement</key><true/>' \
	  '</dict>' \
	  '</plist>' > CrossMouse.app/Contents/Info.plist
	codesign --force --deep --sign - CrossMouse.app 2>/dev/null || true

clean:
	rm -rf crossmouse crossmouse.exe CrossMouse.app
