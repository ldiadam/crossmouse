#ifndef CROSSMOUSE_LAYOUT_H
#define CROSSMOUSE_LAYOUT_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "protocol.h"

typedef struct {
    cm_edge_t edge;
    int edge_offset;   /* -100..100: percent of master edge length from center */
    int client_scale;  /* 50..200: percent relative size of client display */
} cm_layout_t;

static inline double cm_layout_clamp_d(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline int cm_layout_clamp_i(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline void cm_layout_normalize(cm_layout_t *l) {
    if (!l) return;
    if (l->edge != CM_EDGE_LEFT && l->edge != CM_EDGE_RIGHT &&
        l->edge != CM_EDGE_TOP && l->edge != CM_EDGE_BOTTOM) {
        l->edge = CM_EDGE_RIGHT;
    }
    l->edge_offset = cm_layout_clamp_i(l->edge_offset, -100, 100);
    if (l->client_scale <= 0) l->client_scale = 100;
    l->client_scale = cm_layout_clamp_i(l->client_scale, 50, 200);
}

/* Compute client virtual rectangle in master pixel coordinates (master is [0,0,mw,mh]). */
static inline void cm_layout_client_rect(
    const cm_layout_t *in_layout,
    int mw, int mh,
    int cw, int ch,
    double *out_x, double *out_y,
    double *out_w, double *out_h) {
    cm_layout_t l = *in_layout;
    cm_layout_normalize(&l);

    if (mw <= 0) mw = 1920;
    if (mh <= 0) mh = 1080;
    if (cw <= 0 || ch <= 0) {
        cw = mw;
        ch = mh;
    }

    double scale = (double)l.client_scale / 100.0;
    double w = (double)cw * scale;
    double h = (double)ch * scale;
    double x = 0.0;
    double y = 0.0;

    if (l.edge == CM_EDGE_LEFT || l.edge == CM_EDGE_RIGHT) {
        x = (l.edge == CM_EDGE_RIGHT) ? (double)mw : -w;
        double raw_y = ((double)mh - h) * 0.5 + ((double)l.edge_offset / 100.0) * (double)mh;
        double min_ov = ((double)mh < h ? (double)mh : h) * 0.15;
        if (min_ov < 24.0) min_ov = 24.0;
        double min_y = -h + min_ov;
        double max_y = (double)mh - min_ov;
        if (min_y > max_y) {
            y = ((double)mh - h) * 0.5;
        } else {
            y = cm_layout_clamp_d(raw_y, min_y, max_y);
        }
    } else {
        y = (l.edge == CM_EDGE_BOTTOM) ? (double)mh : -h;
        double raw_x = ((double)mw - w) * 0.5 + ((double)l.edge_offset / 100.0) * (double)mw;
        double min_ov = ((double)mw < w ? (double)mw : w) * 0.15;
        if (min_ov < 24.0) min_ov = 24.0;
        double min_x = -w + min_ov;
        double max_x = (double)mw - min_ov;
        if (min_x > max_x) {
            x = ((double)mw - w) * 0.5;
        } else {
            x = cm_layout_clamp_d(raw_x, min_x, max_x);
        }
    }

    if (out_x) *out_x = x;
    if (out_y) *out_y = y;
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

/* Map master cursor position along the shared edge to client norm (0..65535).
 * Returns false if cursor is outside the overlapping crossing zone. */
static inline bool cm_layout_master_to_client_norm(
    const cm_layout_t *l,
    int mw, int mh,
    int cw, int ch,
    int pos_along_edge,
    int32_t *out_norm) {
    double cx, cy, cw_v, ch_v;
    cm_layout_client_rect(l, mw, mh, cw, ch, &cx, &cy, &cw_v, &ch_v);

    double start, span;
    if (l->edge == CM_EDGE_LEFT || l->edge == CM_EDGE_RIGHT) {
        start = cy;
        span = ch_v;
    } else {
        start = cx;
        span = cw_v;
    }

    if (span <= 1.0) return false;
    double p = (double)pos_along_edge;
    if (p < start || p > start + span) {
        return false;
    }

    double t = cm_layout_clamp_d((p - start) / span, 0.0, 1.0);
    int32_t norm = (int32_t)(t * 65535.0 + 0.5);
    if (norm < 0) norm = 0;
    if (norm > 65535) norm = 65535;
    if (out_norm) *out_norm = norm;
    return true;
}

/* Map returning client norm (0..65535) back to master pixel coordinate along the shared edge. */
static inline int32_t cm_layout_client_norm_to_master_px(
    const cm_layout_t *l,
    int mw, int mh,
    int cw, int ch,
    int32_t norm) {
    double cx, cy, cw_v, ch_v;
    cm_layout_client_rect(l, mw, mh, cw, ch, &cx, &cy, &cw_v, &ch_v);

    double t = cm_layout_clamp_d((double)norm / 65535.0, 0.0, 1.0);
    if (l->edge == CM_EDGE_LEFT || l->edge == CM_EDGE_RIGHT) {
        int32_t py = (int32_t)(cy + t * ch_v + 0.5);
        return cm_layout_clamp_i(py, 0, mh > 1 ? mh - 1 : 0);
    } else {
        int32_t px = (int32_t)(cx + t * cw_v + 0.5);
        return cm_layout_clamp_i(px, 0, mw > 1 ? mw - 1 : 0);
    }
}

/* Compute snapped edge and edge_offset from a dragged client center (in master pixel coords). */
static inline void cm_layout_snap_from_drag(
    int mw, int mh,
    int cw, int ch,
    int client_scale,
    double drag_cx, double drag_cy,
    cm_edge_t *out_edge,
    int *out_offset) {
    if (mw <= 0) mw = 1920;
    if (mh <= 0) mh = 1080;
    if (cw <= 0 || ch <= 0) {
        cw = mw;
        ch = mh;
    }
    client_scale = cm_layout_clamp_i(client_scale > 0 ? client_scale : 100, 50, 200);
    double scale = (double)client_scale / 100.0;
    double w = (double)cw * scale;
    double h = (double)ch * scale;

    double nx = (drag_cx - (double)mw * 0.5) / ((double)mw * 0.5);
    double ny = (drag_cy - (double)mh * 0.5) / ((double)mh * 0.5);

    cm_edge_t edge;
    int offset = 0;

    if (fabs(nx) >= fabs(ny)) {
        edge = (nx >= 0.0) ? CM_EDGE_RIGHT : CM_EDGE_LEFT;
        double top = drag_cy - h * 0.5;
        double center_top = ((double)mh - h) * 0.5;
        double bottom_top = (double)mh - h;
        double snap = (double)mh * 0.04;

        if (fabs(top - 0.0) <= snap) top = 0.0;
        else if (fabs(top - center_top) <= snap) top = center_top;
        else if (fabs(top - bottom_top) <= snap) top = bottom_top;

        double min_ov = ((double)mh < h ? (double)mh : h) * 0.15;
        if (min_ov < 24.0) min_ov = 24.0;
        double min_y = -h + min_ov;
        double max_y = (double)mh - min_ov;
        if (min_y <= max_y) {
            top = cm_layout_clamp_d(top, min_y, max_y);
        }

        double pct = ((top - center_top) / (double)mh) * 100.0;
        offset = cm_layout_clamp_i((int)lround(pct), -100, 100);
    } else {
        edge = (ny >= 0.0) ? CM_EDGE_BOTTOM : CM_EDGE_TOP;
        double left = drag_cx - w * 0.5;
        double center_left = ((double)mw - w) * 0.5;
        double right_left = (double)mw - w;
        double snap = (double)mw * 0.04;

        if (fabs(left - 0.0) <= snap) left = 0.0;
        else if (fabs(left - center_left) <= snap) left = center_left;
        else if (fabs(left - right_left) <= snap) left = right_left;

        double min_ov = ((double)mw < w ? (double)mw : w) * 0.15;
        if (min_ov < 24.0) min_ov = 24.0;
        double min_x = -w + min_ov;
        double max_x = (double)mw - min_ov;
        if (min_x <= max_x) {
            left = cm_layout_clamp_d(left, min_x, max_x);
        }

        double pct = ((left - center_left) / (double)mw) * 100.0;
        offset = cm_layout_clamp_i((int)lround(pct), -100, 100);
    }

    if (out_edge) *out_edge = edge;
    if (out_offset) *out_offset = offset;
}

#endif /* CROSSMOUSE_LAYOUT_H */
