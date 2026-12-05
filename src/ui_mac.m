#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#include "ui.h"

@interface CMAppDelegate : NSObject <NSApplicationDelegate>
@property (strong, nonatomic) NSStatusItem *statusItem;
@property (strong, nonatomic) NSMenuItem *statusMenuItem;
@property (strong, nonatomic) NSMenuItem *masterItem;
@property (strong, nonatomic) NSMenuItem *clientItem;
@property (strong, nonatomic) NSMenuItem *edgeLeftItem;
@property (strong, nonatomic) NSMenuItem *edgeRightItem;
@property (strong, nonatomic) NSMenuItem *edgeTopItem;
@property (strong, nonatomic) NSMenuItem *edgeBottomItem;
@property (strong, nonatomic) NSMenuItem *swapItem;
@property (strong, nonatomic) NSTimer *statusTimer;
@end

static cm_config_t g_ui_cfg;

@implementation CMAppDelegate

- (void)syncMenuChecks {
    self.masterItem.state = (g_ui_cfg.role == ROLE_MASTER) ? NSControlStateValueOn : NSControlStateValueOff;
    self.clientItem.state = (g_ui_cfg.role == ROLE_CLIENT) ? NSControlStateValueOn : NSControlStateValueOff;

    self.edgeLeftItem.state   = (g_ui_cfg.edge == CM_EDGE_LEFT)   ? NSControlStateValueOn : NSControlStateValueOff;
    self.edgeRightItem.state  = (g_ui_cfg.edge == CM_EDGE_RIGHT)  ? NSControlStateValueOn : NSControlStateValueOff;
    self.edgeTopItem.state    = (g_ui_cfg.edge == CM_EDGE_TOP)    ? NSControlStateValueOn : NSControlStateValueOff;
    self.edgeBottomItem.state = (g_ui_cfg.edge == CM_EDGE_BOTTOM) ? NSControlStateValueOn : NSControlStateValueOff;

    self.swapItem.state = g_ui_cfg.swap_cmd_ctrl ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)restartService {
    cm_config_save(&g_ui_cfg);
    [self syncMenuChecks];
    cm_app_start(&g_ui_cfg);
    [self refreshStatus:nil];
}

- (void)refreshStatus:(NSTimer *)timer {
    (void)timer;
    char buf[128];
    cm_app_get_status(buf, sizeof(buf));
    self.statusMenuItem.title = [NSString stringWithUTF8String:buf];
}

- (void)selectMaster:(id)sender {
    (void)sender;
    g_ui_cfg.role = ROLE_MASTER;
    [self restartService];
}

- (void)selectClient:(id)sender {
    (void)sender;
    g_ui_cfg.role = ROLE_CLIENT;
    [self restartService];
}

- (void)selectEdge:(id)sender {
    NSMenuItem *item = (NSMenuItem *)sender;
    g_ui_cfg.edge = (cm_edge_t)item.tag;
    [self restartService];
}

- (void)toggleSwap:(id)sender {
    (void)sender;
    g_ui_cfg.swap_cmd_ctrl = !g_ui_cfg.swap_cmd_ctrl;
    [self restartService];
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

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;

    self.statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    self.statusItem.button.image = [self createMenuBarIcon];
    self.statusItem.button.toolTip = @"CrossMouse";

    NSMenu *menu = [[NSMenu alloc] init];

    self.statusMenuItem = [[NSMenuItem alloc] initWithTitle:@"Starting..." action:nil keyEquivalent:@""];
    self.statusMenuItem.enabled = NO;
    [menu addItem:self.statusMenuItem];
    [menu addItem:[NSMenuItem separatorItem]];

    self.masterItem = [[NSMenuItem alloc] initWithTitle:@"Master (Share this Mac)"
                                                 action:@selector(selectMaster:)
                                          keyEquivalent:@""];
    self.masterItem.target = self;
    [menu addItem:self.masterItem];

    self.clientItem = [[NSMenuItem alloc] initWithTitle:@"Client (Control this Mac)"
                                                 action:@selector(selectClient:)
                                          keyEquivalent:@""];
    self.clientItem.target = self;
    [menu addItem:self.clientItem];
    [menu addItem:[NSMenuItem separatorItem]];

    self.edgeLeftItem = [[NSMenuItem alloc] initWithTitle:@"Edge: Left" action:@selector(selectEdge:) keyEquivalent:@""];
    self.edgeLeftItem.tag = CM_EDGE_LEFT;
    self.edgeLeftItem.target = self;
    [menu addItem:self.edgeLeftItem];

    self.edgeRightItem = [[NSMenuItem alloc] initWithTitle:@"Edge: Right" action:@selector(selectEdge:) keyEquivalent:@""];
    self.edgeRightItem.tag = CM_EDGE_RIGHT;
    self.edgeRightItem.target = self;
    [menu addItem:self.edgeRightItem];

    self.edgeTopItem = [[NSMenuItem alloc] initWithTitle:@"Edge: Top" action:@selector(selectEdge:) keyEquivalent:@""];
    self.edgeTopItem.tag = CM_EDGE_TOP;
    self.edgeTopItem.target = self;
    [menu addItem:self.edgeTopItem];

    self.edgeBottomItem = [[NSMenuItem alloc] initWithTitle:@"Edge: Bottom" action:@selector(selectEdge:) keyEquivalent:@""];
    self.edgeBottomItem.tag = CM_EDGE_BOTTOM;
    self.edgeBottomItem.target = self;
    [menu addItem:self.edgeBottomItem];

    [menu addItem:[NSMenuItem separatorItem]];

    self.swapItem = [[NSMenuItem alloc] initWithTitle:@"Swap Ctrl <-> Cmd"
                                               action:@selector(toggleSwap:)
                                        keyEquivalent:@""];
    self.swapItem.target = self;
    [menu addItem:self.swapItem];
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *privItem = [[NSMenuItem alloc] initWithTitle:@"Open Privacy & Security..."
                                                      action:@selector(openPrivacy:)
                                               keyEquivalent:@""];
    privItem.target = self;
    [menu addItem:privItem];

    NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:@"Quit CrossMouse"
                                                      action:@selector(quitApp:)
                                               keyEquivalent:@"q"];
    quitItem.target = self;
    [menu addItem:quitItem];

    self.statusItem.menu = menu;

    [self syncMenuChecks];
    cm_app_start(&g_ui_cfg);
    [self refreshStatus:nil];

    self.statusTimer = [NSTimer scheduledTimerWithTimeInterval:1.0
                                                        target:self
                                                      selector:@selector(refreshStatus:)
                                                      userInfo:nil
                                                       repeats:YES];
}

@end

int cm_ui_run(cm_config_t *initial_cfg) {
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
