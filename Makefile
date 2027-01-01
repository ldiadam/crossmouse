CC := gcc
VERSION ?= 1.2.3
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -DCM_VERSION_RAW=$(VERSION)

SRCS := src/main.c src/app.c src/net.c src/crypto.c

ifeq ($(OS),Windows_NT)
    TARGET := crossmouse.exe
    SRCS += src/platform_win.c src/ui_win.c src/service_win.c src/updater_win.c
    RES_OBJ := assets/crossmouse_res.o
    LDFLAGS := -mwindows -lws2_32 -luser32 -lshell32 -lgdi32 -ladvapi32 -lwtsapi32 -lwinhttp -lbcrypt
else
    UNAME_S := $(shell uname -s)
    TARGET := crossmouse
    RES_OBJ :=
    ifeq ($(UNAME_S),Darwin)
        CC := clang
        CFLAGS += -fobjc-arc
        SRCS += src/platform_mac.c src/ui_mac.m src/updater_mac.m
        LDFLAGS := -framework ApplicationServices -framework Cocoa -framework Security -lpthread
    endif
endif

all: $(TARGET)

assets/crossmouse_res.o: assets/crossmouse.rc assets/crossmouse.ico
	windres $< -O coff -o $@

$(TARGET): $(SRCS) $(RES_OBJ)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(RES_OBJ) $(LDFLAGS)

app: $(TARGET)
	mkdir -p CrossMouse.app/Contents/MacOS CrossMouse.app/Contents/Resources
	cp $(TARGET) CrossMouse.app/Contents/MacOS/crossmouse
	cp assets/AppIcon.icns CrossMouse.app/Contents/Resources/AppIcon.icns
	cp assets/icon.svg CrossMouse.app/Contents/Resources/icon.svg
	printf '%s\n' \
	  '<?xml version="1.0" encoding="UTF-8"?>' \
	  '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
	  '<plist version="1.0">' \
	  '<dict>' \
	  '  <key>CFBundleName</key><string>CrossMouse</string>' \
	  '  <key>CFBundleDisplayName</key><string>CrossMouse</string>' \
	  '  <key>CFBundleIdentifier</key><string>com.crossmouse.app</string>' \
	  '  <key>CFBundleVersion</key><string>$(VERSION)</string>' \
	  '  <key>CFBundleShortVersionString</key><string>$(VERSION)</string>' \
	  '  <key>CFBundleExecutable</key><string>crossmouse</string>' \
	  '  <key>CFBundleIconFile</key><string>AppIcon</string>' \
	  '  <key>CFBundlePackageType</key><string>APPL</string>' \
	  '  <key>LSUIElement</key><true/>' \
	  '</dict>' \
	  '</plist>' > CrossMouse.app/Contents/Info.plist
	codesign --force --deep --sign - CrossMouse.app 2>/dev/null || true

clean:
	rm -rf crossmouse crossmouse.exe CrossMouse.app assets/crossmouse_res.o
