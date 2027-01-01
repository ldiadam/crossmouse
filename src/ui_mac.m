#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"
#include "ui.h"
#include "updater.h"

static cm_config_t g_ui_cfg;

typedef struct {
    int slot;
    bool connected;
    char ip[64];
    int cw, ch;
    cm_layout_t layout;
    double cx, cy, cw_v, ch_v;
    NSRect rc;
} mac_canvas_client_t;

typedef struct {
    double px_scale;
    double origin_x;
    double origin_y;
    int mw, mh;
    NSRect master_rc;
    int count;
    mac_canvas_client_t items[CM_MAX_CLIENTS];
} mac_canvas_scene_t;

static void mac_build_canvas_scene(CGFloat canvas_w, CGFloat canvas_h, mac_canvas_scene_t *s) {
    memset(s, 0, sizeof(*s));
    s->mw = 1920;
    s->mh = 1080;
    cm_platform_get_screen_size(&s->mw, &s->mh);
    if (s->mw <= 0) s->mw = 1920;
    if (s->mh <= 0) s->mh = 1080;

    cm_client_info_t raw[CM_MAX_CLIENTS];
    int connected_cnt = cm_app_get_clients(raw);

    if (connected_cnt > 0) {
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (!raw[i].connected) continue;
            mac_canvas_client_t *it = &s->items[s->count++];
            it->slot = raw[i].slot;
            it->connected = true;
            snprintf(it->ip, sizeof(it->ip), "%s", raw[i].ip);
            it->cw = raw[i].screen_w > 0 ? raw[i].screen_w : s->mw;
            it->ch = raw[i].screen_h > 0 ? raw[i].screen_h : s->mh;
            it->layout = raw[i].layout;
            it->layout.client_scale = 100;
            cm_layout_normalize(&it->layout);
            cm_layout_client_rect(&it->layout, s->mw, s->mh, it->cw, it->ch,
                                  &it->cx, &it->cy, &it->cw_v, &it->ch_v);
        }
    } else {
        mac_canvas_client_t *it = &s->items[0];
        s->count = 1;
        it->slot = -1;
        it->connected = false;
        it->ip[0] = '\0';
        it->cw = s->mw;
        it->ch = s->mh;
        it->layout.edge = g_ui_cfg.edge;
        it->layout.edge_offset = g_ui_cfg.edge_offset;
        it->layout.client_scale = 100;
        cm_layout_normalize(&it->layout);
        cm_layout_client_rect(&it->layout, s->mw, s->mh, it->cw, it->ch,
                              &it->cx, &it->cy, &it->cw_v, &it->ch_v);
    }

    double pad = 12.0;
    double avail_w = (double)canvas_w - pad * 2.0;
    double avail_h = (double)canvas_h - pad * 2.0;
    if (avail_w < 40.0) avail_w = 40.0;
    if (avail_h < 40.0) avail_h = 40.0;

    double max_side_w = (double)s->mw * 1.5;
    double max_side_h = (double)s->mh * 1.5;
    for (int i = 0; i < s->count; i++) {
        double sw = (double)s->mw * 0.5 + s->items[i].cw_v;
        double sh = (double)s->mh * 0.5 + s->items[i].ch_v;
        if (sw > max_side_w) max_side_w = sw;
        if (sh > max_side_h) max_side_h = sh;
    }

    double sx = avail_w / (max_side_w * 2.0);
    double sy = avail_h / (max_side_h * 2.0);
    s->px_scale = (sx < sy) ? sx : sy;

    s->origin_x = (double)canvas_w * 0.5 - (double)s->mw * 0.5 * s->px_scale;
    s->origin_y = (double)canvas_h * 0.5 - (double)s->mh * 0.5 * s->px_scale;

    s->master_rc = NSMakeRect(
        (CGFloat)s->origin_x,
        (CGFloat)s->origin_y,
        (CGFloat)((double)s->mw * s->px_scale),
        (CGFloat)((double)s->mh * s->px_scale));

    for (int i = 0; i < s->count; i++) {
        mac_canvas_client_t *it = &s->items[i];
        it->rc = NSMakeRect(
            (CGFloat)(s->origin_x + it->cx * s->px_scale),
            (CGFloat)(s->origin_y + it->cy * s->px_scale),
            (CGFloat)(it->cw_v * s->px_scale),
            (CGFloat)(it->ch_v * s->px_scale));
    }
}

@interface CMArrangeView : NSView
@property (assign, nonatomic) BOOL dragging;
@property (assign, nonatomic) int selectedSlot;
@property (assign, nonatomic) double grabDx;
@property (assign, nonatomic) double grabDy;
@property (copy, nonatomic) void (^onSelectionChanged)(void);
@end

@implementation CMArrangeView

- (instancetype)initWithFrame:(NSRect)frameRect {
    self = [super initWithFrame:frameRect];
    if (self) {
        _selectedSlot = -1;
    }
    return self;
}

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

    NSBezierPath *bg = [NSBezierPath bezierPathWithRoundedRect:b xRadius:6.0 yRadius:6.0];
    [[NSColor colorWithRed:0.10 green:0.12 blue:0.15 alpha:1.0] setFill];
    [bg fill];

    [[NSColor colorWithRed:0.18 green:0.21 blue:0.26 alpha:1.0] setFill];
    for (CGFloat y = 14.0; y < b.size.height; y += 16.0) {
        for (CGFloat x = 14.0; x < b.size.width; x += 16.0) {
            NSRectFill(NSMakeRect(x, y, 1.5, 1.5));
        }
    }

    mac_canvas_scene_t s;
    mac_build_canvas_scene(b.size.width, b.size.height, &s);

    NSString *sub1 = [NSString stringWithFormat:@"%dx%d", s.mw, s.mh];
    [self drawCard:s.master_rc
              fill:[NSColor colorWithRed:0.15 green:0.39 blue:0.92 alpha:1.0]
            border:[NSColor colorWithRed:0.58 green:0.77 blue:0.99 alpha:1.0]
               num:@"1"
               sub:sub1];

    NSArray<NSColor *> *fills = @[
        [NSColor colorWithRed:0.09 green:0.64 blue:0.29 alpha:1.0],
        [NSColor colorWithRed:0.05 green:0.58 blue:0.53 alpha:1.0],
        [NSColor colorWithRed:0.49 green:0.23 blue:0.93 alpha:1.0],
        [NSColor colorWithRed:0.85 green:0.47 blue:0.02 alpha:1.0]
    ];
    NSArray<NSColor *> *borders = @[
        [NSColor colorWithRed:0.53 green:0.94 blue:0.67 alpha:1.0],
        [NSColor colorWithRed:0.37 green:0.92 blue:0.83 alpha:1.0],
        [NSColor colorWithRed:0.77 green:0.71 blue:0.99 alpha:1.0],
        [NSColor colorWithRed:0.99 green:0.88 blue:0.28 alpha:1.0]
    ];

    for (int i = 0; i < s.count; i++) {
        const mac_canvas_client_t *it = &s.items[i];
        int numVal = (it->slot >= 0) ? (it->slot + 2) : 2;
        NSString *numStr = [NSString stringWithFormat:@"%d", numVal];
        NSString *sub = it->connected
            ? [NSString stringWithFormat:@"%dx%d", it->cw, it->ch]
            : @"Waiting";

        NSColor *cFill = it->connected
            ? fills[(NSUInteger)(it->slot % CM_MAX_CLIENTS)]
            : [NSColor colorWithRed:0.23 green:0.29 blue:0.36 alpha:1.0];
        BOOL isSel = (self.dragging && self.selectedSlot == it->slot) ||
                     (it->connected && self.selectedSlot == it->slot && s.count > 1);
        NSColor *cBorder = isSel
            ? [NSColor colorWithRed:0.98 green:0.80 blue:0.08 alpha:1.0]
            : (it->connected
                ? borders[(NSUInteger)(it->slot % CM_MAX_CLIENTS)]
                : [NSColor colorWithRed:0.58 green:0.64 blue:0.72 alpha:1.0]);

        [self drawCard:it->rc fill:cFill border:cBorder num:numStr sub:sub];

        /* Shared crossing seam */
        NSBezierPath *seam = [NSBezierPath bezierPath];
        seam.lineWidth = 3.0;
        [[NSColor colorWithRed:0.22 green:0.74 blue:0.97 alpha:1.0] setStroke];
        if (it->layout.edge == CM_EDGE_RIGHT || it->layout.edge == CM_EDGE_LEFT) {
            CGFloat sx = (it->layout.edge == CM_EDGE_RIGHT) ? NSMaxX(s.master_rc) : NSMinX(s.master_rc);
            CGFloat sy1 = MAX(NSMinY(s.master_rc), NSMinY(it->rc));
            CGFloat sy2 = MIN(NSMaxY(s.master_rc), NSMaxY(it->rc));
            if (sy2 > sy1) {
                [seam moveToPoint:NSMakePoint(sx, sy1 + 2.0)];
                [seam lineToPoint:NSMakePoint(sx, sy2 - 2.0)];
                [seam stroke];
            }
        } else {
            CGFloat sy = (it->layout.edge == CM_EDGE_BOTTOM) ? NSMaxY(s.master_rc) : NSMinY(s.master_rc);
            CGFloat sx1 = MAX(NSMinX(s.master_rc), NSMinX(it->rc));
            CGFloat sx2 = MIN(NSMaxX(s.master_rc), NSMaxX(it->rc));
            if (sx2 > sx1) {
                [seam moveToPoint:NSMakePoint(sx1 + 2.0, sy)];
                [seam lineToPoint:NSMakePoint(sx2 - 2.0, sy)];
                [seam stroke];
            }
        }
    }

    [[NSColor colorWithRed:0.24 green:0.28 blue:0.34 alpha:1.0] setStroke];
    bg.lineWidth = 1.0;
    [bg stroke];
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
    mac_canvas_scene_t s;
    mac_build_canvas_scene(self.bounds.size.width, self.bounds.size.height, &s);

    for (int i = s.count - 1; i >= 0; i--) {
        if (NSPointInRect(pt, s.items[i].rc)) {
            self.dragging = YES;
            self.selectedSlot = s.items[i].slot;
            double mx = ((double)pt.x - s.origin_x) / s.px_scale;
            double my = ((double)pt.y - s.origin_y) / s.px_scale;
            self.grabDx = mx - (s.items[i].cx + s.items[i].cw_v * 0.5);
            self.grabDy = my - (s.items[i].cy + s.items[i].ch_v * 0.5);
            if (self.onSelectionChanged) self.onSelectionChanged();
            [self setNeedsDisplay:YES];
            break;
        }
    }
}

- (void)mouseDragged:(NSEvent *)event {
    if (!self.dragging) return;
    NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
    mac_canvas_scene_t s;
    mac_build_canvas_scene(self.bounds.size.width, self.bounds.size.height, &s);

    const mac_canvas_client_t *target = NULL;
    for (int i = 0; i < s.count; i++) {
        if (s.items[i].slot == self.selectedSlot) {
            target = &s.items[i];
            break;
        }
    }
    if (!target) return;

    double mx = ((double)pt.x - s.origin_x) / s.px_scale;
    double my = ((double)pt.y - s.origin_y) / s.px_scale;
    double drag_cx = mx - self.grabDx;
    double drag_cy = my - self.grabDy;

    cm_edge_t new_edge = target->layout.edge;
    int new_offset = target->layout.edge_offset;
    cm_layout_snap_from_drag(s.mw, s.mh, target->cw, target->ch, 100,
                             drag_cx, drag_cy, &new_edge, &new_offset);
    if (new_edge != target->layout.edge || new_offset != target->layout.edge_offset) {
        if (target->slot >= 0) {
            cm_app_update_client_layout(target->slot, new_edge, new_offset);
            cm_config_set_client_layout(&g_ui_cfg, target->ip, new_edge, new_offset);
            if (s.count == 1) {
                g_ui_cfg.edge = new_edge;
                g_ui_cfg.edge_offset = new_offset;
            }
        } else {
            g_ui_cfg.edge = new_edge;
            g_ui_cfg.edge_offset = new_offset;
            cm_app_update_client_layout(-1, new_edge, new_offset);
        }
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
@property (strong, nonatomic) NSBox *arrBox;
@property (strong, nonatomic) CMArrangeView *arrangeView;
@property (strong, nonatomic) NSTextField *arrInfoLabel;
@property (strong, nonatomic) NSButton *resetLayoutButton;
@property (strong, nonatomic) NSBox *settingsBox;
@property (strong, nonatomic) NSButton *masterRadio;
@property (strong, nonatomic) NSButton *clientRadio;
@property (strong, nonatomic) NSButton *swapCheckbox;
@property (strong, nonatomic) NSTextField *hostLabel;
@property (strong, nonatomic) NSTextField *hostField;
@property (strong, nonatomic) NSButton *applyButton;
@property (strong, nonatomic) NSScrollView *logScroll;
@property (strong, nonatomic) NSTextView *logTextView;
@property (strong, nonatomic) NSButton *clearButton;
@property (strong, nonatomic) NSButton *privButton;
@property (strong, nonatomic) NSButton *quitButton;
@property (strong, nonatomic) NSTimer *statusTimer;
@property (assign, nonatomic) long lastLogSize;
@property (assign, nonatomic) unsigned int lastClientsSig;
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

- (void)updateArrangeInfoLabel {
    cm_client_info_t raw[CM_MAX_CLIENTS];
    int cnt = cm_app_get_clients(raw);
    if (cnt == 0) {
        self.arrInfoLabel.stringValue = @"Drag screen 2 to set position";
        return;
    }

    int target = self.arrangeView.selectedSlot;
    if (target < 0 || target >= CM_MAX_CLIENTS || !raw[target].connected) {
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (raw[i].connected) {
                target = i;
                break;
            }
        }
    }

    if (target >= 0 && target < CM_MAX_CLIENTS && raw[target].connected) {
        if (raw[target].screen_w > 0 && raw[target].screen_h > 0) {
            self.arrInfoLabel.stringValue = [NSString stringWithFormat:@"Screen %d: %dx%d (%s)",
                target + 2, raw[target].screen_w, raw[target].screen_h, raw[target].ip];
        } else {
            self.arrInfoLabel.stringValue = [NSString stringWithFormat:@"Screen %d: %s",
                target + 2, raw[target].ip];
        }
    }
}

- (void)applyRoleLayout {
    BOOL isMaster = (g_ui_cfg.role == ROLE_MASTER);
    self.arrBox.hidden = !isMaster;
    self.hostLabel.hidden = isMaster;
    self.hostField.hidden = isMaster;
    self.applyButton.hidden = isMaster;

    CGFloat contentH = isMaster ? 496.0 : 336.0;
    NSRect oldFrame = self.window.frame;
    NSRect newFrame = [self.window frameRectForContentRect:NSMakeRect(0, 0, 440.0, contentH)];
    newFrame.origin.x = oldFrame.origin.x;
    newFrame.origin.y = oldFrame.origin.y + oldFrame.size.height - newFrame.size.height;
    [self.window setFrame:newFrame display:YES];

    self.statusLabel.frame = NSMakeRect(16, contentH - 34, 408, 22);

    if (isMaster) {
        self.arrBox.frame = NSMakeRect(16, 272, 408, 186);
        self.settingsBox.frame = NSMakeRect(16, 178, 408, 84);
        self.masterRadio.frame = NSMakeRect(12, 40, 184, 22);
        self.clientRadio.frame = NSMakeRect(206, 40, 180, 22);
        self.swapCheckbox.frame = NSMakeRect(12, 12, 180, 22);
    } else {
        self.settingsBox.frame = NSMakeRect(16, 178, 408, 114);
        self.masterRadio.frame = NSMakeRect(12, 68, 184, 22);
        self.clientRadio.frame = NSMakeRect(206, 68, 180, 22);
        self.swapCheckbox.frame = NSMakeRect(12, 40, 180, 22);
        self.hostLabel.frame = NSMakeRect(12, 10, 74, 20);
        self.hostField.frame = NSMakeRect(90, 8, 214, 22);
        self.applyButton.frame = NSMakeRect(310, 6, 82, 26);
    }

    self.logScroll.frame = NSMakeRect(16, 48, 408, 122);
    self.clearButton.frame = NSMakeRect(16, 12, 96, 26);
    self.privButton.frame = NSMakeRect(118, 12, 114, 26);
    self.quitButton.frame = NSMakeRect(344, 12, 80, 26);
}

- (void)syncControls {
    BOOL isMaster = (g_ui_cfg.role == ROLE_MASTER);
    BOOL isClient = (g_ui_cfg.role == ROLE_CLIENT);

    self.masterRadio.state = isMaster ? NSControlStateValueOn : NSControlStateValueOff;
    self.clientRadio.state = isClient ? NSControlStateValueOn : NSControlStateValueOff;
    self.swapCheckbox.state = g_ui_cfg.swap_cmd_ctrl ? NSControlStateValueOn : NSControlStateValueOff;

    const char *host = g_ui_cfg.peer_host[0] ? g_ui_cfg.peer_host : "auto";
    self.hostField.stringValue = [NSString stringWithUTF8String:host];

    [self applyRoleLayout];
    [self updateArrangeInfoLabel];
    [self.arrangeView setNeedsDisplay:YES];
}

- (unsigned int)computeClientsSig {
    cm_client_info_t raw[CM_MAX_CLIENTS];
    cm_app_get_clients(raw);
    unsigned int sig = 2166136261u;
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        sig = (sig ^ (unsigned int)raw[i].connected) * 16777619u;
        sig = (sig ^ (unsigned int)raw[i].screen_w) * 16777619u;
        sig = (sig ^ (unsigned int)raw[i].screen_h) * 16777619u;
        sig = (sig ^ (unsigned int)raw[i].layout.edge) * 16777619u;
        sig = (sig ^ (unsigned int)(raw[i].layout.edge_offset + 200)) * 16777619u;
    }
    return sig;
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
    } else if (strstr(buf, "Sending") || strstr(buf, "Receiving")) {
        dotColor = [NSColor systemBlueColor];
    } else if (strstr(buf, "Waiting") || strstr(buf, "Searching") ||
               strstr(buf, "Connecting") || strstr(buf, "Update") || strstr(buf, "Wrong")) {
        dotColor = [NSColor systemOrangeColor];
    }
    self.statusLabel.stringValue = [NSString stringWithFormat:@"●  %@", s];
    self.statusLabel.textColor = dotColor;

    if (g_ui_cfg.role == ROLE_MASTER) {
        unsigned int sig = [self computeClientsSig];
        if (sig != self.lastClientsSig) {
            self.lastClientsSig = sig;
            [self updateArrangeInfoLabel];
            [self.arrangeView setNeedsDisplay:YES];
        }
    }

    [self refreshLogBox];
}

- (void)restartService {
    cm_config_save(&g_ui_cfg);
    [self syncControls];
    cm_app_start(&g_ui_cfg);
    [self refreshStatus:nil];
}

- (void)onResetLayout:(id)sender {
    (void)sender;
    static const cm_edge_t defEdges[CM_MAX_CLIENTS] = {
        CM_EDGE_RIGHT, CM_EDGE_LEFT, CM_EDGE_TOP, CM_EDGE_BOTTOM
    };
    cm_client_info_t raw[CM_MAX_CLIENTS];
    int cnt = cm_app_get_clients(raw);
    if (cnt > 0) {
        int idx = 0;
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (!raw[i].connected) continue;
            cm_edge_t e = defEdges[idx % CM_MAX_CLIENTS];
            idx++;
            cm_app_update_client_layout(i, e, 0);
            cm_config_set_client_layout(&g_ui_cfg, raw[i].ip, e, 0);
        }
    }
    g_ui_cfg.edge = CM_EDGE_RIGHT;
    g_ui_cfg.edge_offset = 0;
    cm_config_save(&g_ui_cfg);
    [self.arrangeView setNeedsDisplay:YES];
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

- (void)checkForUpdatesManual:(BOOL)manual {
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_LOW, 0), ^{
        cm_update_info_t info;
        bool ok = cm_updater_check(false, &info);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ok && info.has_update) {
                [NSApp activateIgnoringOtherApps:YES];
                NSAlert *alert = [[NSAlert alloc] init];
                alert.alertStyle = NSAlertStyleInformational;
                alert.messageText = [NSString stringWithFormat:@"CrossMouse %s is available", info.tag_name];
                alert.informativeText = [NSString stringWithFormat:
                    @"Current version: v%s\n\nWhat's New:\n%s", CM_VERSION, info.changelog];
                [alert addButtonWithTitle:@"Download & Open DMG"];
                [alert addButtonWithTitle:@"View on GitHub"];
                [alert addButtonWithTitle:@"Later"];

                NSModalResponse resp = [alert runModal];
                if (resp == NSAlertFirstButtonReturn) {
                    cm_update_info_t copy = info;
                    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
                        cm_updater_apply(&copy, false);
                    });
                } else if (resp == NSAlertSecondButtonReturn) {
                    NSURL *url = [NSURL URLWithString:[NSString stringWithUTF8String:info.html_url]];
                    if (url) [[NSWorkspace sharedWorkspace] openURL:url];
                }
            } else if (manual) {
                [NSApp activateIgnoringOtherApps:YES];
                NSAlert *alert = [[NSAlert alloc] init];
                alert.alertStyle = NSAlertStyleInformational;
                if (ok) {
                    alert.messageText = @"You're up to date!";
                    alert.informativeText = [NSString stringWithFormat:@"CrossMouse v%s is the latest version.", CM_VERSION];
                } else {
                    alert.messageText = @"Update Check Failed";
                    alert.informativeText = @"Could not reach GitHub Releases. Please check your internet connection.";
                }
                [alert addButtonWithTitle:@"OK"];
                [alert runModal];
            }
        });
    });
}

- (void)onCheckForUpdates:(id)sender {
    (void)sender;
    [self checkForUpdatesManual:YES];
}

- (void)onSleepOrWake:(NSNotification *)notification {
    (void)notification;
    cm_app_on_sleep_wake();
    [self refreshStatus:nil];
}

- (void)quitApp:(id)sender {
    (void)sender;
    [self.statusTimer invalidate];
    cm_app_stop();
    [NSApp terminate:nil];
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
    [sender orderOut:nil];
    return NO;
}

- (void)buildWindow {
    NSRect frame = NSMakeRect(0, 0, 440, 496);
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
    self.statusLabel.frame = NSMakeRect(16, 462, 408, 22);
    self.statusLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    [cv addSubview:self.statusLabel];

    /* Screen Arrangement box (Master only) */
    self.arrBox = [[NSBox alloc] initWithFrame:NSMakeRect(16, 272, 408, 186)];
    self.arrBox.title = @"Screen Arrangement";
    [cv addSubview:self.arrBox];

    NSView *acv = self.arrBox.contentView;
    self.arrangeView = [[CMArrangeView alloc] initWithFrame:NSMakeRect(8, 34, 384, 126)];
    __weak CMAppDelegate *weakSelf = self;
    self.arrangeView.onSelectionChanged = ^{
        [weakSelf updateArrangeInfoLabel];
    };
    [acv addSubview:self.arrangeView];

    self.arrInfoLabel = [NSTextField labelWithString:@"Drag screen 2 to set position"];
    self.arrInfoLabel.frame = NSMakeRect(8, 8, 304, 18);
    self.arrInfoLabel.lineBreakMode = NSLineBreakByTruncatingTail;
    [acv addSubview:self.arrInfoLabel];

    self.resetLayoutButton = [NSButton buttonWithTitle:@"Reset"
                                                target:self
                                                action:@selector(onResetLayout:)];
    self.resetLayoutButton.frame = NSMakeRect(318, 4, 76, 26);
    [acv addSubview:self.resetLayoutButton];

    /* Settings box */
    self.settingsBox = [[NSBox alloc] initWithFrame:NSMakeRect(16, 178, 408, 114)];
    self.settingsBox.title = @"Settings";
    [cv addSubview:self.settingsBox];

    NSView *bcv = self.settingsBox.contentView;
    self.masterRadio = [NSButton radioButtonWithTitle:@"Master (Share this Mac)"
                                               target:self
                                               action:@selector(onRoleChanged:)];
    [bcv addSubview:self.masterRadio];

    self.clientRadio = [NSButton radioButtonWithTitle:@"Client (Auto-connect)"
                                               target:self
                                               action:@selector(onRoleChanged:)];
    [bcv addSubview:self.clientRadio];

    self.swapCheckbox = [NSButton checkboxWithTitle:@"Swap Ctrl <-> Cmd"
                                             target:self
                                             action:@selector(onSwapChanged:)];
    [bcv addSubview:self.swapCheckbox];

    self.hostLabel = [NSTextField labelWithString:@"Master IP:"];
    [bcv addSubview:self.hostLabel];

    self.hostField = [[NSTextField alloc] initWithFrame:NSMakeRect(90, 8, 214, 22)];
    self.hostField.placeholderString = @"auto";
    self.hostField.target = self;
    self.hostField.action = @selector(onApplyHost:);
    [bcv addSubview:self.hostField];

    self.applyButton = [NSButton buttonWithTitle:@"Connect"
                                          target:self
                                          action:@selector(onApplyHost:)];
    [bcv addSubview:self.applyButton];

    /* Logs & footer */
    self.logScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 48, 408, 122)];
    self.logScroll.hasVerticalScroller = YES;
    self.logScroll.borderType = NSBezelBorder;

    self.logTextView = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 392, 122)];
    self.logTextView.editable = NO;
    self.logTextView.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    self.logScroll.documentView = self.logTextView;
    [cv addSubview:self.logScroll];

    self.clearButton = [NSButton buttonWithTitle:@"Clear Logs"
                                          target:self
                                          action:@selector(clearLogs:)];
    [cv addSubview:self.clearButton];

    self.privButton = [NSButton buttonWithTitle:@"Permissions..."
                                         target:self
                                         action:@selector(openPrivacy:)];
    [cv addSubview:self.privButton];

    self.quitButton = [NSButton buttonWithTitle:@"Quit"
                                         target:self
                                         action:@selector(quitApp:)];
    [cv addSubview:self.quitButton];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    self.lastLogSize = -1;
    self.lastClientsSig = 0;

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

    NSMenuItem *updItem = [[NSMenuItem alloc] initWithTitle:@"Check for Updates..."
                                                     action:@selector(onCheckForUpdates:)
                                              keyEquivalent:@""];
    updItem.target = self;
    [menu addItem:updItem];
    [menu addItem:[NSMenuItem separatorItem]];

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

    NSNotificationCenter *wsnc = [[NSWorkspace sharedWorkspace] notificationCenter];
    [wsnc addObserver:self selector:@selector(onSleepOrWake:) name:NSWorkspaceWillSleepNotification object:nil];
    [wsnc addObserver:self selector:@selector(onSleepOrWake:) name:NSWorkspaceDidWakeNotification object:nil];

    self.statusTimer = [NSTimer scheduledTimerWithTimeInterval:0.5
                                                        target:self
                                                      selector:@selector(refreshStatus:)
                                                      userInfo:nil
                                                       repeats:YES];
    [self checkForUpdatesManual:NO];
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

bool cm_mac_get_clipboard_file(char *out_path, size_t out_len) {
    if (!out_path || out_len == 0) return false;
    out_path[0] = '\0';
    @autoreleasepool {
        NSPasteboard *pb = [NSPasteboard generalPasteboard];
        NSDictionary *opts = @{ NSPasteboardURLReadingFileURLsOnlyKey: @YES };
        NSArray *urls = [pb readObjectsForClasses:@[[NSURL class]] options:opts];
        if (urls && urls.count > 0) {
            NSURL *url = urls[0];
            if ([url isKindOfClass:[NSURL class]] && url.isFileURL && url.path.length > 0) {
                snprintf(out_path, out_len, "%s", url.path.UTF8String);
                return true;
            }
        }
    }
    return false;
}

void cm_mac_set_clipboard_file(const char *path_utf8) {
    if (!path_utf8 || !path_utf8[0]) return;
    @autoreleasepool {
        NSString *path = [NSString stringWithUTF8String:path_utf8];
        if (!path) return;
        NSURL *url = [NSURL fileURLWithPath:path];
        if (!url) return;
        NSPasteboard *pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        [pb writeObjects:@[url]];
    }
}

#endif /* __APPLE__ */
