/*
 * osd_gps.h - the model's position out of the flight controller's OSD text. No I/O, no clock,
 * no threads: hook.c feeds it, test/ runs it on the PC.
 *
 * The goggles get the OSD as DisplayPort messages: [2] clear, [3][row][col][attr][text] write.
 * How each firmware prints a coordinate (read from their sources):
 *   Betaflight, Rotorflight   0x89 (lat) or 0x98 (lon), then
 *       "52.4205123" / "-9.5981234"      seven decimals
 *       "52.4205"                        four decimals
 *       52<deg>25'13.8"N                 degrees, minutes, seconds
 *     or 0x1E 0x1F "9F4FC8C7+6MX"        plus code (Open Location Code), both in one
 *   INAV                      0x03 (lat) or 0x04 (lon), then the number with '.', or with the dot
 *                             inside the digits around it (0xA1.. "N." and 0xB1.. ".N")
 * A blinking coordinate (attr bit 6) means that the GPS lost its fix: the number is frozen.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef OSD_GPS_H
#define OSD_GPS_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define OG_ROWS 24
#define OG_COLS 64
#define OG_ATTR_BLINK 0x40

enum { OG_LAT = 1, OG_LON = 2 };

typedef struct { int32_t lat, lon; } og_pos;           /* degrees * 1e7 */

typedef struct {
    uint8_t cell[OG_ROWS][OG_COLS], attr[OG_ROWS][OG_COLS];
    int lat_row, lon_row;                               /* where the values stand, -1: nowhere */
    og_pos now;
    int blink_lat, blink_lon;
    int have;                                           /* pos holds an accepted position */
    int lost;                                           /* the FC says the GPS has no fix (any more) */
    og_pos pos;
    int64_t pos_ms;                                     /* when pos was last confirmed */
    og_pos maybe;                                       /* a jump that has to prove itself */
    int maybe_n;
} og_state;

static inline int og_digit(uint8_t c) { return c >= '0' && c <= '9'; }

static inline void og_clear(og_state *s) {
    memset(s->cell, ' ', sizeof s->cell);
    memset(s->attr, 0, sizeof s->attr);
    s->lat_row = s->lon_row = -1;
}

static inline void og_init(og_state *s) {
    memset(s, 0, sizeof *s);
    og_clear(s);
}

/* metres between two positions; flat-earth is plenty for a jump check */
static inline double og_metres(og_pos a, og_pos b) {
    double dy = (a.lat - (double)b.lat) * 0.0111319;
    double dx = (a.lon - (double)b.lon) * 0.0111319 * cos((a.lat * 1e-7) * 0.017453292519943295);
    return sqrt(dx * dx + dy * dy);
}

/* One coordinate at t[0..n). Returns 1 and degrees * 1e7. */
static inline int og_number(const uint8_t *t, int n, int which, int32_t *out) {
    int i = 0, neg = 0, digits = 0, dot = 0;
    int64_t whole = 0, frac = 0;
    if (i < n && t[i] == '-') { neg = 1; i++; }
    while (i < n && digits < 4) {
        if (og_digit(t[i])) whole = whole * 10 + (t[i++] - '0');
        else if (t[i] >= 0xA1 && t[i] <= 0xAA) { whole = whole * 10 + (t[i++] - 0xA1); digits++; dot = 1; break; }
        else break;
        digits++;
    }
    if (!digits || digits > 3) return 0;
    if (!dot && i < n && t[i] == '.') { dot = 1; i++; }
    if (dot) {
        int f = 0;
        if (i < n && t[i] >= 0xB1 && t[i] <= 0xBA) { frac = t[i++] - 0xB1; f = 1; }
        while (i < n && f < 7 && og_digit(t[i])) { frac = frac * 10 + (t[i++] - '0'); f++; }
        if (f < 4) return 0;                            /* cut off, or not a coordinate */
        while (f++ < 7) frac *= 10;
    } else {                                            /* <deg>mm'ss.s"N */
        if (i + 9 > n || !og_digit(t[i + 1]) || !og_digit(t[i + 2]) || t[i + 3] != '\'' ||
            !og_digit(t[i + 4]) || !og_digit(t[i + 5]) || t[i + 6] != '.' || !og_digit(t[i + 7]) || t[i + 8] != '"')
            return 0;
        int m = (t[i + 1] - '0') * 10 + t[i + 2] - '0';
        int ds = ((t[i + 4] - '0') * 10 + t[i + 5] - '0') * 10 + t[i + 7] - '0';
        if (m > 59 || ds > 599 || i + 9 >= n) return 0;
        uint8_t h = t[i + 9];
        if (which == OG_LAT ? (h != 'N' && h != 'S') : (h != 'E' && h != 'W')) return 0;
        neg = h == 'S' || h == 'W';
        frac = ((int64_t)(m * 600 + ds) * 10000000 + 18000) / 36000;
    }
    int64_t v = whole * 10000000 + frac;
    if (v > (which == OG_LAT ? 900000000LL : 1800000000LL)) return 0;
    *out = (int32_t)(neg ? -v : v);
    return 1;
}

/* A full plus code, 8 digits '+' 2 or 3 more; the middle of its cell. */
static inline int og_pluscode(const uint8_t *t, int n, og_pos *out) {
    static const char set[] = "23456789CFGHJMPQRVWX";
    int d[11], k = 0;
    for (int i = 0; i < n && k < 11; i++) {
        if (i == 8) { if (t[i] != '+') return 0; continue; }
        const char *p = t[i] ? strchr(set, t[i]) : NULL;
        if (!p) break;
        d[k++] = (int)(p - set);
    }
    if (k < 10) return 0;
    int64_t lat = 0, lon = 0, step = 200000000;         /* 20 degrees */
    for (int i = 0; i < 10; i += 2, step /= 20) { lat += d[i] * step; lon += d[i + 1] * step; }
    int64_t cell = 1250;                                /* the pair cell: 1/8000 degree */
    if (k == 11) {                                      /* 5 rows of 4 columns in it */
        lat += d[10] / 4 * (cell / 5) + cell / 10;
        lon += (d[10] % 4) * cell / 4 + cell / 8;
    } else { lat += cell / 2; lon += cell / 2; }
    lat -= 900000000; lon -= 1800000000;
    if (lat > 900000000 || lon > 1800000000) return 0;
    out->lat = (int32_t)lat; out->lon = (int32_t)lon;
    return 1;
}

static inline void og_scan_row(og_state *s, int row) {
    const uint8_t *c = s->cell[row];
    int lat = 0, lon = 0;
    for (int i = 0; i + 1 < OG_COLS; i++) {
        og_pos p;
        int32_t v;
        int blink = !!(s->attr[row][i] & OG_ATTR_BLINK);
        if (!lat && (c[i] == 0x89 || c[i] == 0x03) && og_number(c + i + 1, OG_COLS - i - 1, OG_LAT, &v)) {
            s->now.lat = v; s->blink_lat = blink; lat = 1;
        } else if (!lon && (c[i] == 0x98 || c[i] == 0x04) && og_number(c + i + 1, OG_COLS - i - 1, OG_LON, &v)) {
            s->now.lon = v; s->blink_lon = blink; lon = 1;
        } else if (!lat && !lon && c[i] == 0x1E && c[i + 1] == 0x1F && og_pluscode(c + i + 2, OG_COLS - i - 2, &p)) {
            s->now = p; s->blink_lat = s->blink_lon = blink; lat = lon = 1;
        }
    }
    if (lat) s->lat_row = row; else if (s->lat_row == row) s->lat_row = -1;
    if (lon) s->lon_row = row; else if (s->lon_row == row) s->lon_row = -1;
}

/* The pair on the canvas becomes the position, unless it is no fix, frozen or a glitch. */
static inline void og_accept(og_state *s, int64_t ms) {
    if (s->lat_row < 0 || s->lon_row < 0) return;
    if (!s->now.lat && !s->now.lon) { if (!s->have) s->lost = 1; return; }   /* 0,0: never had a fix */
    int blink = s->blink_lat || s->blink_lon;
    if (blink && s->have) { s->lost = 1; return; }
    if (s->have) {
        double reach = 500 + 0.1 * (double)(ms - s->pos_ms);                 /* 100 m/s */
        if (og_metres(s->now, s->pos) > reach) {
            if (!s->maybe_n || og_metres(s->now, s->maybe) > 500) s->maybe_n = 0;
            s->maybe = s->now;
            if (++s->maybe_n < 5) return;
        }
    }
    s->maybe_n = 0;
    s->have = 1;
    s->lost = blink;
    s->pos = s->now;
    s->pos_ms = ms;
}

/* One DisplayPort payload. */
static inline void og_feed(og_state *s, const uint8_t *d, size_t len, int64_t ms) {
    if (len < 1) return;
    if (d[0] == 2) { og_clear(s); return; }
    if (d[0] != 3 || len <= 4 || d[1] >= OG_ROWS || d[2] >= OG_COLS) return;
    size_t n = len - 4, room = (size_t)(OG_COLS - d[2]);
    if (n > room) n = room;
    memcpy(&s->cell[d[1]][d[2]], d + 4, n);
    memset(&s->attr[d[1]][d[2]], d[3], n);
    int lat = s->lat_row, lon = s->lon_row;
    og_scan_row(s, d[1]);
    /* only a write that brought a coordinate confirms the position */
    if (s->lat_row == d[1] || s->lon_row == d[1] || lat != s->lat_row || lon != s->lon_row) og_accept(s, ms);
}

#endif
