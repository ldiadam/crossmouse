#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"

@interface CMAppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (strong, nonatomic) NSStatusItem *statusItem;
@property (strong, nonatomic) NSMenuItem *statusMenuItem;
@property (strong, nonatomic) NSWindow *window;
@property (strong, nonatomic) NSTextField *statusLabel;
@property (strong, nonatomic) NSButton *masterRadio;
@property (strong, nonatomic) NSButton *clientRadio;
@property (strong, nonatomic) NSPopUpButton *edgePopup;
@property (strong, nonatomic) NSButton *swapCheckbox;
@property (strong, nonatomic) NSTextField *hostField;
@property (strong, nonatomic) NSButton *applyButton;
@property (strong, nonatomic) NSTextView *logTextView;
@property (strong, nonatomic) NSTimer *statusTimer;
@property (assign, nonatomic) long lastLogSize;
@end

static cm_config_t g_ui_cfg;

@implementation CMAppDelegate

- (NSImage *)createMenuBarIcon {
    NSSize size = NSMakeSize(18, 18);
    NSImage *img = [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect dstRect) {
        (void)dstRect;
        [[NSColor blackColor] setStroke];
        [[NSColor blackColor] setFill];

        NSBezierPath *left = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(1.5, 4.0, 6.0, 10.0)
                                                             xRadius:1.4 yRadius:1.4];
        left.lineWidth = 1.4;
        [left stroke];

        NSBezierPath *right = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(10.5, 4.0, 6.0, 10.0)
                                                              xRadius:1.4 yRadius:1.4];
        right.lineWidth = 1.4;
        [right stroke];

        NSBezierPath *cursor = [NSBezierPath bezierPath];
        [cursor moveToPoint:NSMakePoint(7.0, 11.5)];
        [cursor lineToPoint:NSMakePoint(12.2, 8.2)];
        [cursor lineToPoint:NSMakePoint(9.6, 7.6)];
        [cursor lineToPoint:NSMakePoint(10.8, 5.2)];
        [cursor lineToPoint:NSMakePoint(9.5, 4.6)];
        [cursor lineToPoint:NSMakePoint(8.3, 7.0)];
        [cursor lineToPoint:NSMakePoint(6.7, 5.6)];
        [cursor closePath];
        [cursor fill];
        return YES;
    }];
    img.template = YES;
    return img;
}

- (void)syncControls {
    self.masterRadio.state = (g_ui_cfg.role == ROLE_MASTER) ? NSControlStateValueOn : NSControlStateValueOff;
    self.clientRadio.state = (g_ui_cfg.role == ROLE_CLIENT) ? NSControlStateValueOn : NSControlStateValueOff;

    NSInteger idx = 1;
    switch (g_ui_cfg.edge) {
        case CM_EDGE_LEFT: idx = 0; break;
        case CM_EDGE_RIGHT: idx = 1; break;
        case CM_EDGE_TOP: idx = 2; break;
        case CM_EDGE_BOTTOM: idx = 3; break;
    }
    [self.edgePopup selectItemAtIndex:idx];
    self.swapCheckbox.state = g_ui_cfg.swap_cmd_ctrl ? NSControlStateValueOn : NSControlStateValueOff;

    const char *host = g_ui_cfg.peer_host[0] ? g_ui_cfg.peer_host : "auto";
    self.hostField.stringValue = [NSString stringWithUTF8String:host];
    BOOL isClient = (g_ui_cfg.role == ROLE_CLIENT);
    self.hostField.enabled = isClient;
    self.applyButton.enabled = isClient;
}

- (void)refreshLogBox {
    char log_path[512];
    if (!self.logTextView || !cm_app_get_log_path(log_path, sizeof(log_path))) return;

    FILE *fp = fopen(log_path, "rb");
    if (!fp) return;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz == self.lastLogSize || sz < 0) {
        fclose(fp);
        return;
    }
    self.lastLogSize = sz;

    long start = (sz > 4096) ? (sz - 4096) : 0;
    long read_len = sz - start;
    fseek(fp, start, SEEK_SET);
    char *raw = (char *)malloc((size_t)read_len + 1);
    if (!raw) {
        fclose(fp);
        return;
    }
    size_t n = fread(raw, 1, (size_t)read_len, fp);
    raw[n] = '\0';
    fclose(fp);

    NSString *str = [NSString stringWithUTF8String:raw];
    free(raw);
    if (str) {
        self.logTextView.string = str;
        [self.logTextView scrollRangeToVisible:NSMakeRange(str.length, 0)];
    }
}

- (void)clearLogs:(id)sender {
    (void)sender;
    char log_path[512];
    if (cm_app_get_log_path(log_path, sizeof(log_path))) {
        FILE *fp = fopen(log_path, "w");
        if (fp) fclose(fp);
    }
    self.lastLogSize = -1;
    self.logTextView.string = @"";
}

- (void)refreshStatus:(NSTimer *)timer {
    (void)timer;
    char buf[256];
    cm_app_get_status(buf, sizeof(buf));
    NSString *s = [NSString stringWithUTF8String:buf];
    self.statusMenuItem.title = s;

    NSColor *dotColor = [NSColor secondaryLabelColor];
    if (strstr(buf, "Connected")) {
        dotColor = [NSColor systemGreenColor];
    } else if (strstr(buf, "Waiting") || strstr(buf, "Searching") || strstr(buf, "Connecting")) {
        dotColor = [NSColor systemOrangeColor];
    }
    self.statusLabel.stringValue = [NSString stringWithFormat:@"●  %@", s];
    self.statusLabel.textColor = dotColor;

    [self refreshLogBox];
}

- (void)restartService {
    cm_config_save(&g_ui_cfg);
    [self syncControls];
    cm_app_start(&g_ui_cfg);
    [self refreshStatus:nil];
}

- (void)onRoleChanged:(id)sender {
    g_ui_cfg.role = (sender == self.masterRadio) ? ROLE_MASTER : ROLE_CLIENT;
    [self restartService];
}

- (void)onEdgeChanged:(id)sender {
    (void)sender;
    static const cm_edge_t edges[4] = {
        CM_EDGE_LEFT, CM_EDGE_RIGHT, CM_EDGE_TOP, CM_EDGE_BOTTOM
    };
    NSInteger idx = self.edgePopup.indexOfSelectedItem;
    if (idx >= 0 && idx < 4) {
        g_ui_cfg.edge = edges[idx];
        [self restartService];
    }
}

- (void)onSwapChanged:(id)sender {
    (void)sender;
    g_ui_cfg.swap_cmd_ctrl = (self.swapCheckbox.state == NSControlStateValueOn);
    [self restartService];
}

- (void)onApplyHost:(id)sender {
    (void)sender;
    NSString *trimmed = [self.hostField.stringValue
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    const char *val = (trimmed.length > 0) ? trimmed.UTF8String : "auto";
    snprintf(g_ui_cfg.peer_host, sizeof(g_ui_cfg.peer_host), "%s", val);
    [self restartService];
}

- (void)openWindow:(id)sender {
    (void)sender;
    [NSApp activateIgnoringOtherApps:YES];
    [self.window makeKeyAndOrderFront:nil];
}

- (void)openPrivacy:(id)sender {
    (void)sender;
    NSURL *url = [NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"];
    [[NSWorkspace sharedWorkspace] openURL:url];
}

- (void)quitApp:(id)sender {
    (void)sender;
    [self.statusTimer invalidate];
    cm_app_stop();
    [NSApp terminate:nil];
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    [self quitApp:nil];
    return YES;
}

- (void)buildWindow {
    NSRect frame = NSMakeRect(0, 0, 420, 362);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:style
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"CrossMouse";
    self.window.delegate = self;
    [self.window center];

    NSView *cv = self.window.contentView;

    self.statusLabel = [NSTextField labelWithString:@"●  Starting..."];
    self.statusLabel.frame = NSMakeRect(16, 326, 388, 22);
    self.statusLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    [cv addSubview:self.statusLabel];

    NSBox *box = [[NSBox alloc] initWithFrame:NSMakeRect(16, 194, 388, 124)];
    box.title = @"Settings";
    [cv addSubview:box];

    NSView *bcv = box.contentView;
    self.masterRadio = [NSButton radioButtonWithTitle:@"Master (Share this Mac)"
                                               target:self
                                               action:@selector(onRoleChanged:)];
    self.masterRadio.frame = NSMakeRect(12, 74, 180, 22);
    [bcv addSubview:self.masterRadio];

    self.clientRadio = [NSButton radioButtonWithTitle:@"Client (Auto-connect)"
                                               target:self
                                               action:@selector(onRoleChanged:)];
    self.clientRadio.frame = NSMakeRect(198, 74, 174, 22);
    [bcv addSubview:self.clientRadio];

    NSTextField *edgeLbl = [NSTextField labelWithString:@"Screen Edge:"];
    edgeLbl.frame = NSMakeRect(12, 42, 84, 20);
    [bcv addSubview:edgeLbl];

    self.edgePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(98, 38, 104, 26) pullsDown:NO];
    [self.edgePopup addItemsWithTitles:@[@"Left", @"Right", @"Top", @"Bottom"]];
    self.edgePopup.target = self;
    self.edgePopup.action = @selector(onEdgeChanged:);
    [bcv addSubview:self.edgePopup];

    self.swapCheckbox = [NSButton checkboxWithTitle:@"Swap Ctrl <-> Cmd"
                                             target:self
                                             action:@selector(onSwapChanged:)];
    self.swapCheckbox.frame = NSMakeRect(216, 41, 158, 22);
    [bcv addSubview:self.swapCheckbox];

    NSTextField *hostLbl = [NSTextField labelWithString:@"Master IP:"];
    hostLbl.frame = NSMakeRect(12, 10, 84, 20);
    [bcv addSubview:hostLbl];

    self.hostField = [[NSTextField alloc] initWithFrame:NSMakeRect(100, 8, 186, 22)];
    self.hostField.placeholderString = @"auto";
    self.hostField.target = self;
    self.hostField.action = @selector(onApplyHost:);
    [bcv addSubview:self.hostField];

    self.applyButton = [NSButton buttonWithTitle:@"Connect"
                                          target:self
                                          action:@selector(onApplyHost:)];
    self.applyButton.frame = NSMakeRect(292, 6, 82, 26);
    [bcv addSubview:self.applyButton];

    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 48, 388, 136)];
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;

    self.logTextView = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 372, 136)];
    self.logTextView.editable = NO;
    self.logTextView.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    scroll.documentView = self.logTextView;
    [cv addSubview:scroll];

    NSButton *clearBtn = [NSButton buttonWithTitle:@"Clear Logs"
                                            target:self
                                            action:@selector(clearLogs:)];
    clearBtn.frame = NSMakeRect(16, 12, 96, 26);
    [cv addSubview:clearBtn];

    NSButton *privBtn = [NSButton buttonWithTitle:@"Permissions..."
                                           target:self
                                           action:@selector(openPrivacy:)];
    privBtn.frame = NSMakeRect(118, 12, 114, 26);
    [cv addSubview:privBtn];

    NSButton *quitBtn = [NSButton buttonWithTitle:@"Quit"
                                           target:self
                                           action:@selector(quitApp:)];
    quitBtn.frame = NSMakeRect(324, 12, 80, 26);
    [cv addSubview:quitBtn];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    self.lastLogSize = -1;

    self.statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    self.statusItem.button.image = [self createMenuBarIcon];
    self.statusItem.button.toolTip = @"CrossMouse";

    NSMenu *menu = [[NSMenu alloc] init];

    self.statusMenuItem = [[NSMenuItem alloc] initWithTitle:@"Starting..." action:nil keyEquivalent:@""];
    self.statusMenuItem.enabled = NO;
    [menu addItem:self.statusMenuItem];
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *openItem = [[NSMenuItem alloc] initWithTitle:@"Open CrossMouse"
                                                      action:@selector(openWindow:)
                                               keyEquivalent:@""];
    openItem.target = self;
    [menu addItem:openItem];

    NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:@"Quit CrossMouse"
                                                      action:@selector(quitApp:)
                                               keyEquivalent:@"q"];
    quitItem.target = self;
    [menu addItem:quitItem];

    self.statusItem.menu = menu;

    [self buildWindow];
    [self syncControls];
    cm_app_start(&g_ui_cfg);
    [self refreshStatus:nil];
    [self openWindow:nil];

    self.statusTimer = [NSTimer scheduledTimerWithTimeInterval:0.5
                                                        target:self
                                                      selector:@selector(refreshStatus:)
                                                      userInfo:nil
                                                       repeats:YES];
}

@end

int cm_ui_run(cm_config_t *initial_cfg) {
    char log_path[512];
    if (cm_app_get_log_path(log_path, sizeof(log_path))) {
        freopen(log_path, "w", stdout);
        freopen(log_path, "w", stderr);
        setvbuf(stdout, NULL, _IOLBF, 0);
        setvbuf(stderr, NULL, _IOLBF, 0);
    }

    g_ui_cfg = *initial_cfg;
    if (g_ui_cfg.role == ROLE_NONE) {
        g_ui_cfg.role = ROLE_MASTER;
    }

    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        CMAppDelegate *delegate = [[CMAppDelegate alloc] init];
        [app setDelegate:delegate];
        [app run];
    }
    return 0;
}

#endif /* __APPLE__ */
