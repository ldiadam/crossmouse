#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"
#include "ui.h"

static cm_config_t g_ui_cfg;

typedef struct {
    double px_scale;
    double origin_x;
    double origin_y;
    NSRect master_rc;
    NSRect client_rc;
    double cx, cy, cw_v, ch_v;
    int mw, mh, cw, ch;
    bool has_peer;
} mac_canvas_geom_t;

static void mac_get_display_sizes(int *mw, int *mh, int *cw, int *ch, bool *has_peer) {
    int lmw = 1920, lmh = 1080;
    cm_platform_get_screen_size(&lmw, &lmh);
    if (lmw <= 0) lmw = 1920;
    if (lmh <= 0) lmh = 1080;

    int lcw = 0, lch = 0;
    bool peer = cm_app_get_peer_screen(&lcw, &lch);
    if (!peer || lcw <= 0 || lch <= 0) {
        lcw = lmw;
        lch = lmh;
        peer = false;
    }

    if (mw) *mw = lmw;
    if (mh) *mh = lmh;
    if (cw) *cw = lcw;
    if (ch) *ch = lch;
    if (has_peer) *has_peer = peer;
}

static void mac_compute_canvas_geom(CGFloat canvas_w, CGFloat canvas_h, mac_canvas_geom_t *g) {
    memset(g, 0, sizeof(*g));
    mac_get_display_sizes(&g->mw, &g->mh, &g->cw, &g->ch, &g->has_peer);

    cm_layout_t layout = {
        .edge = g_ui_cfg.edge,
        .edge_offset = g_ui_cfg.edge_offset,
        .client_scale = g_ui_cfg.client_scale
    };
    cm_layout_normalize(&layout);
    cm_layout_client_rect(&layout, g->mw, g->mh, g->cw, g->ch, &g->cx, &g->cy, &g->cw_v, &g->ch_v);

    double pad = 12.0;
    double avail_w = (double)canvas_w - pad * 2.0;
    double avail_h = (double)canvas_h - pad * 2.0;
    if (avail_w < 40.0) avail_w = 40.0;
    if (avail_h < 40.0) avail_h = 40.0;

    double max_side_w = (double)g->mw * 0.5 + g->cw_v;
    double max_side_h = (double)g->mh * 0.5 + g->ch_v;
    double ref_w = (double)g->mw * 0.5 + ((double)g->mw > (double)g->cw ? (double)g->mw : (double)g->cw);
    double ref_h = (double)g->mh * 0.5 + ((double)g->mh > (double)g->ch ? (double)g->mh : (double)g->ch);
    if (max_side_w < ref_w) max_side_w = ref_w;
    if (max_side_h < ref_h) max_side_h = ref_h;

    double sx = avail_w / (max_side_w * 2.0);
    double sy = avail_h / (max_side_h * 2.0);
    g->px_scale = (sx < sy) ? sx : sy;

    g->origin_x = (double)canvas_w * 0.5 - (double)g->mw * 0.5 * g->px_scale;
    g->origin_y = (double)canvas_h * 0.5 - (double)g->mh * 0.5 * g->px_scale;

    g->master_rc = NSMakeRect(
        (CGFloat)g->origin_x,
        (CGFloat)g->origin_y,
        (CGFloat)((double)g->mw * g->px_scale),
        (CGFloat)((double)g->mh * g->px_scale));

    g->client_rc = NSMakeRect(
        (CGFloat)(g->origin_x + g->cx * g->px_scale),
        (CGFloat)(g->origin_y + g->cy * g->px_scale),
        (CGFloat)(g->cw_v * g->px_scale),
        (CGFloat)(g->ch_v * g->px_scale));
}

@interface CMArrangeView : NSView
@property (assign, nonatomic) BOOL dragging;
@property (assign, nonatomic) double grabDx;
@property (assign, nonatomic) double grabDy;
@end

@implementation CMArrangeView

- (BOOL)isFlipped {
    return YES;
}

- (void)drawCard:(NSRect)rc fill:(NSColor *)fill border:(NSColor *)border
             num:(NSString *)num sub:(NSString *)sub {
    NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:rc xRadius:6.0 yRadius:6.0];
    [fill setFill];
    [path fill];
    [border setStroke];
    path.lineWidth = 1.8;
    [path stroke];

    NSMutableParagraphStyle *ps = [[NSMutableParagraphStyle alloc] init];
    ps.alignment = NSTextAlignmentCenter;

    if (rc.size.height >= 34.0) {
        NSDictionary *numAttrs = @{
            NSFontAttributeName: [NSFont systemFontOfSize:15 weight:NSFontWeightBold],
            NSForegroundColorAttributeName: [NSColor whiteColor],
            NSParagraphStyleAttributeName: ps
        };
        NSDictionary *subAttrs = @{
            NSFontAttributeName: [NSFont systemFontOfSize:10 weight:NSFontWeightRegular],
            NSForegroundColorAttributeName: [NSColor colorWithRed:0.86 green:0.92 blue:1.0 alpha:0.92],
            NSParagraphStyleAttributeName: ps
        };
        CGFloat midY = rc.origin.y + rc.size.height * 0.5;
        [num drawInRect:NSMakeRect(rc.origin.x, midY - 16.0, rc.size.width, 18.0) withAttributes:numAttrs];
        [sub drawInRect:NSMakeRect(rc.origin.x, midY + 1.0, rc.size.width, 14.0) withAttributes:subAttrs];
    } else {
        NSDictionary *numAttrs = @{
            NSFontAttributeName: [NSFont systemFontOfSize:12 weight:NSFontWeightBold],
            NSForegroundColorAttributeName: [NSColor whiteColor],
            NSParagraphStyleAttributeName: ps
        };
        [num drawInRect:NSMakeRect(rc.origin.x, rc.origin.y + (rc.size.height - 15.0) * 0.5, rc.size.width, 16.0)
         withAttributes:numAttrs];
    }
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    NSRect b = self.bounds;

    /* Background */
    NSBezierPath *bg = [NSBezierPath bezierPathWithRoundedRect:b xRadius:6.0 yRadius:6.0];
    [[NSColor colorWithRed:0.10 green:0.12 blue:0.15 alpha:1.0] setFill];
    [bg fill];

    /* Subtle dot grid */
    [[NSColor colorWithRed:0.18 green:0.21 blue:0.26 alpha:1.0] setFill];
    for (CGFloat y = 14.0; y < b.size.height; y += 16.0) {
        for (CGFloat x = 14.0; x < b.size.width; x += 16.0) {
            NSRectFill(NSMakeRect(x, y, 1.5, 1.5));
        }
    }

    if (g_ui_cfg.role == ROLE_CLIENT) {
        NSMutableParagraphStyle *ps = [[NSMutableParagraphStyle alloc] init];
        ps.alignment = NSTextAlignmentCenter;
        NSDictionary *attrs = @{
            NSFontAttributeName: [NSFont systemFontOfSize:12 weight:NSFontWeightRegular],
            NSForegroundColorAttributeName: [NSColor colorWithRed:0.61 green:0.64 blue:0.69 alpha:1.0],
            NSParagraphStyleAttributeName: ps
        };
        [@"Display arrangement is configured on the Master"
            drawInRect:NSMakeRect(8.0, (b.size.height - 18.0) * 0.5, b.size.width - 16.0, 18.0)
            withAttributes:attrs];
    } else {
        mac_canvas_geom_t g;
        mac_compute_canvas_geom(b.size.width, b.size.height, &g);

        NSString *sub1 = [NSString stringWithFormat:@"%dx%d", g.mw, g.mh];
        NSString *sub2 = g.has_peer
            ? [NSString stringWithFormat:@"%dx%d", g.cw, g.ch]
            : @"Client";

        [self drawCard:g.master_rc
                  fill:[NSColor colorWithRed:0.15 green:0.39 blue:0.92 alpha:1.0]
                border:[NSColor colorWithRed:0.58 green:0.77 blue:0.99 alpha:1.0]
                   num:@"1"
                   sub:sub1];

        NSColor *cFill = g.has_peer
            ? [NSColor colorWithRed:0.09 green:0.64 blue:0.29 alpha:1.0]
            : [NSColor colorWithRed:0.23 green:0.29 blue:0.36 alpha:1.0];
        NSColor *cBorder = self.dragging
            ? [NSColor colorWithRed:0.98 green:0.80 blue:0.08 alpha:1.0]
            : (g.has_peer
                ? [NSColor colorWithRed:0.53 green:0.94 blue:0.67 alpha:1.0]
                : [NSColor colorWithRed:0.58 green:0.64 blue:0.72 alpha:1.0]);

        [self drawCard:g.client_rc fill:cFill border:cBorder num:@"2" sub:sub2];

        /* Shared active crossing zone highlight */
        NSBezierPath *seam = [NSBezierPath bezierPath];
        seam.lineWidth = 3.0;
        [[NSColor colorWithRed:0.22 green:0.74 blue:0.97 alpha:1.0] setStroke];
        if (g_ui_cfg.edge == CM_EDGE_RIGHT || g_ui_cfg.edge == CM_EDGE_LEFT) {
            CGFloat sx = (g_ui_cfg.edge == CM_EDGE_RIGHT) ? NSMaxX(g.master_rc) : NSMinX(g.master_rc);
            CGFloat sy1 = MAX(NSMinY(g.master_rc), NSMinY(g.client_rc));
            CGFloat sy2 = MIN(NSMaxY(g.master_rc), NSMaxY(g.client_rc));
            if (sy2 > sy1) {
                [seam moveToPoint:NSMakePoint(sx, sy1 + 2.0)];
                [seam lineToPoint:NSMakePoint(sx, sy2 - 2.0)];
                [seam stroke];
            }
        } else {
            CGFloat sy = (g_ui_cfg.edge == CM_EDGE_BOTTOM) ? NSMaxY(g.master_rc) : NSMinY(g.master_rc);
            CGFloat sx1 = MAX(NSMinX(g.master_rc), NSMinX(g.client_rc));
            CGFloat sx2 = MIN(NSMaxX(g.master_rc), NSMaxX(g.client_rc));
            if (sx2 > sx1) {
                [seam moveToPoint:NSMakePoint(sx1 + 2.0, sy)];
                [seam lineToPoint:NSMakePoint(sx2 - 2.0, sy)];
                [seam stroke];
            }
        }

        NSDictionary *hintAttrs = @{
            NSFontAttributeName: [NSFont systemFontOfSize:10 weight:NSFontWeightRegular],
            NSForegroundColorAttributeName: [NSColor colorWithRed:0.58 green:0.64 blue:0.72 alpha:0.9]
        };
        [@"Drag screen 2 to position"
            drawInRect:NSMakeRect(8.0, b.size.height - 17.0, b.size.width - 16.0, 14.0)
            withAttributes:hintAttrs];
    }

    /* Outer border */
    [[NSColor colorWithRed:0.24 green:0.28 blue:0.34 alpha:1.0] setStroke];
    bg.lineWidth = 1.0;
    [bg stroke];
}

- (void)mouseDown:(NSEvent *)event {
    if (g_ui_cfg.role == ROLE_CLIENT) return;
    NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
    mac_canvas_geom_t g;
    mac_compute_canvas_geom(self.bounds.size.width, self.bounds.size.height, &g);

    if (NSPointInRect(pt, g.client_rc)) {
        self.dragging = YES;
        double mx = ((double)pt.x - g.origin_x) / g.px_scale;
        double my = ((double)pt.y - g.origin_y) / g.px_scale;
        self.grabDx = mx - (g.cx + g.cw_v * 0.5);
        self.grabDy = my - (g.cy + g.ch_v * 0.5);
        [self setNeedsDisplay:YES];
    }
}

- (void)mouseDragged:(NSEvent *)event {
    if (!self.dragging || g_ui_cfg.role == ROLE_CLIENT) return;
    NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
    mac_canvas_geom_t g;
    mac_compute_canvas_geom(self.bounds.size.width, self.bounds.size.height, &g);

    double mx = ((double)pt.x - g.origin_x) / g.px_scale;
    double my = ((double)pt.y - g.origin_y) / g.px_scale;
    double drag_cx = mx - self.grabDx;
    double drag_cy = my - self.grabDy;

    cm_edge_t new_edge = g_ui_cfg.edge;
    int new_offset = g_ui_cfg.edge_offset;
    cm_layout_snap_from_drag(g.mw, g.mh, g.cw, g.ch, g_ui_cfg.client_scale,
                             drag_cx, drag_cy, &new_edge, &new_offset);
    if (new_edge != g_ui_cfg.edge || new_offset != g_ui_cfg.edge_offset) {
        g_ui_cfg.edge = new_edge;
        g_ui_cfg.edge_offset = new_offset;
        cm_app_update_layout(g_ui_cfg.edge, g_ui_cfg.edge_offset, g_ui_cfg.client_scale);
        [self setNeedsDisplay:YES];
    }
}

- (void)mouseUp:(NSEvent *)event {
    (void)event;
    if (self.dragging) {
        self.dragging = NO;
        cm_config_save(&g_ui_cfg);
        [self setNeedsDisplay:YES];
    }
}

@end

@interface CMAppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (strong, nonatomic) NSStatusItem *statusItem;
@property (strong, nonatomic) NSMenuItem *statusMenuItem;
@property (strong, nonatomic) NSWindow *window;
@property (strong, nonatomic) NSTextField *statusLabel;
@property (strong, nonatomic) CMArrangeView *arrangeView;
@property (strong, nonatomic) NSSlider *scaleSlider;
@property (strong, nonatomic) NSTextField *scaleLabel;
@property (strong, nonatomic) NSButton *resetLayoutButton;
@property (strong, nonatomic) NSButton *masterRadio;
@property (strong, nonatomic) NSButton *clientRadio;
@property (strong, nonatomic) NSButton *swapCheckbox;
@property (strong, nonatomic) NSTextField *hostField;
@property (strong, nonatomic) NSButton *applyButton;
@property (strong, nonatomic) NSTextView *logTextView;
@property (strong, nonatomic) NSTimer *statusTimer;
@property (assign, nonatomic) long lastLogSize;
@property (assign, nonatomic) int lastPeerW;
@property (assign, nonatomic) int lastPeerH;
@end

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
    BOOL isMaster = (g_ui_cfg.role == ROLE_MASTER);
    BOOL isClient = (g_ui_cfg.role == ROLE_CLIENT);

    self.masterRadio.state = isMaster ? NSControlStateValueOn : NSControlStateValueOff;
    self.clientRadio.state = isClient ? NSControlStateValueOn : NSControlStateValueOff;
    self.swapCheckbox.state = g_ui_cfg.swap_cmd_ctrl ? NSControlStateValueOn : NSControlStateValueOff;

    int scale = cm_layout_clamp_i(g_ui_cfg.client_scale > 0 ? g_ui_cfg.client_scale : 100, 50, 200);
    g_ui_cfg.client_scale = scale;
    self.scaleSlider.integerValue = scale;
    self.scaleSlider.enabled = isMaster;
    self.scaleLabel.stringValue = [NSString stringWithFormat:@"%d%%", scale];
    self.resetLayoutButton.enabled = isMaster;
    [self.arrangeView setNeedsDisplay:YES];

    const char *host = g_ui_cfg.peer_host[0] ? g_ui_cfg.peer_host : "auto";
    self.hostField.stringValue = [NSString stringWithUTF8String:host];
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

    int pw = 0, ph = 0;
    cm_app_get_peer_screen(&pw, &ph);
    if (pw != self.lastPeerW || ph != self.lastPeerH) {
        self.lastPeerW = pw;
        self.lastPeerH = ph;
        [self.arrangeView setNeedsDisplay:YES];
    }

    [self refreshLogBox];
}

- (void)restartService {
    cm_config_save(&g_ui_cfg);
    [self syncControls];
    cm_app_start(&g_ui_cfg);
    [self refreshStatus:nil];
}

- (void)onScaleChanged:(id)sender {
    (void)sender;
    int val = cm_layout_clamp_i((int)self.scaleSlider.integerValue, 50, 200);
    g_ui_cfg.client_scale = val;
    self.scaleLabel.stringValue = [NSString stringWithFormat:@"%d%%", val];
    cm_app_update_layout(g_ui_cfg.edge, g_ui_cfg.edge_offset, g_ui_cfg.client_scale);
    [self.arrangeView setNeedsDisplay:YES];

    NSEvent *ev = [NSApp currentEvent];
    if (ev && ev.type == NSEventTypeLeftMouseUp) {
        cm_config_save(&g_ui_cfg);
    }
}

- (void)onResetLayout:(id)sender {
    (void)sender;
    g_ui_cfg.edge = CM_EDGE_RIGHT;
    g_ui_cfg.edge_offset = 0;
    g_ui_cfg.client_scale = 100;
    [self syncControls];
    cm_app_update_layout(g_ui_cfg.edge, g_ui_cfg.edge_offset, g_ui_cfg.client_scale);
    cm_config_save(&g_ui_cfg);
}

- (void)onRoleChanged:(id)sender {
    g_ui_cfg.role = (sender == self.masterRadio) ? ROLE_MASTER : ROLE_CLIENT;
    [self restartService];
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
    NSRect frame = NSMakeRect(0, 0, 440, 528);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:style
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"CrossMouse";
    self.window.delegate = self;
    [self.window center];

    NSView *cv = self.window.contentView;

    /* Status label at top */
    self.statusLabel = [NSTextField labelWithString:@"●  Starting..."];
    self.statusLabel.frame = NSMakeRect(16, 494, 408, 22);
    self.statusLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    [cv addSubview:self.statusLabel];

    /* Screen Arrangement box */
    NSBox *arrBox = [[NSBox alloc] initWithFrame:NSMakeRect(16, 298, 408, 190)];
    arrBox.title = @"Screen Arrangement";
    [cv addSubview:arrBox];

    NSView *acv = arrBox.contentView;
    self.arrangeView = [[CMArrangeView alloc] initWithFrame:NSMakeRect(8, 36, 384, 128)];
    [acv addSubview:self.arrangeView];

    NSTextField *scTitle = [NSTextField labelWithString:@"Client Size:"];
    scTitle.frame = NSMakeRect(8, 8, 72, 20);
    [acv addSubview:scTitle];

    self.scaleSlider = [NSSlider sliderWithValue:100
                                        minValue:50
                                        maxValue:200
                                          target:self
                                          action:@selector(onScaleChanged:)];
    self.scaleSlider.frame = NSMakeRect(82, 8, 186, 20);
    self.scaleSlider.continuous = YES;
    [acv addSubview:self.scaleSlider];

    self.scaleLabel = [NSTextField labelWithString:@"100%"];
    self.scaleLabel.alignment = NSTextAlignmentRight;
    self.scaleLabel.frame = NSMakeRect(270, 8, 42, 20);
    [acv addSubview:self.scaleLabel];

    self.resetLayoutButton = [NSButton buttonWithTitle:@"Reset"
                                                target:self
                                                action:@selector(onResetLayout:)];
    self.resetLayoutButton.frame = NSMakeRect(318, 4, 76, 26);
    [acv addSubview:self.resetLayoutButton];

    /* Settings box */
    NSBox *box = [[NSBox alloc] initWithFrame:NSMakeRect(16, 178, 408, 114)];
    box.title = @"Settings";
    [cv addSubview:box];

    NSView *bcv = box.contentView;
    self.masterRadio = [NSButton radioButtonWithTitle:@"Master (Share this Mac)"
                                               target:self
                                               action:@selector(onRoleChanged:)];
    self.masterRadio.frame = NSMakeRect(12, 68, 184, 22);
    [bcv addSubview:self.masterRadio];

    self.clientRadio = [NSButton radioButtonWithTitle:@"Client (Auto-connect)"
                                               target:self
                                               action:@selector(onRoleChanged:)];
    self.clientRadio.frame = NSMakeRect(206, 68, 180, 22);
    [bcv addSubview:self.clientRadio];

    self.swapCheckbox = [NSButton checkboxWithTitle:@"Swap Ctrl <-> Cmd"
                                             target:self
                                             action:@selector(onSwapChanged:)];
    self.swapCheckbox.frame = NSMakeRect(12, 40, 180, 22);
    [bcv addSubview:self.swapCheckbox];

    NSTextField *hostLbl = [NSTextField labelWithString:@"Master IP:"];
    hostLbl.frame = NSMakeRect(12, 10, 74, 20);
    [bcv addSubview:hostLbl];

    self.hostField = [[NSTextField alloc] initWithFrame:NSMakeRect(90, 8, 214, 22)];
    self.hostField.placeholderString = @"auto";
    self.hostField.target = self;
    self.hostField.action = @selector(onApplyHost:);
    [bcv addSubview:self.hostField];

    self.applyButton = [NSButton buttonWithTitle:@"Connect"
                                          target:self
                                          action:@selector(onApplyHost:)];
    self.applyButton.frame = NSMakeRect(310, 6, 82, 26);
    [bcv addSubview:self.applyButton];

    /* Logs & footer */
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 48, 408, 122)];
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;

    self.logTextView = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 392, 122)];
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
    quitBtn.frame = NSMakeRect(344, 12, 80, 26);
    [cv addSubview:quitBtn];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    self.lastLogSize = -1;
    self.lastPeerW = 0;
    self.lastPeerH = 0;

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
