/*
 * app.c - the Model Finder screen: a QR code of the last position, the numbers to read, and the
 * earlier flights with Up and Down. The font has no umlauts, so the German texts do without.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "tg_ui.h"
#include "store.h"
#include "qrcodegen.h"

#define CX 260
#define CY 150
#define CW 1400
#define CH 780
#define QR 620                     /* the white square */

enum { T_TITLE, T_NONE, T_HELP1, T_HELP2, T_HELP3, T_LAT, T_LON, T_TIME, T_OK, T_LOST, T_SCAN, T_KEYS, T_BACK, T_FLIGHT, T_NOTIME };
static const char *const TEXT[2][15] = {
    { "Modell-Finder", "Noch keine Position gespeichert", "Das Modell braucht GPS, und im OSD des Flight Controllers",
      "muss die Position stehen (Latitude und Longitude).", "Danach speichert die Brille sie im Flug von selbst.",
      "Breite", "Laenge", "Zuletzt gesehen", "GPS war bis zuletzt in Ordnung", "GPS-Fix ging vorher verloren: Position ist alt",
      "Mit dem Handy scannen", "Hoch / Runter  anderer Flug", "Back  beenden", "Flug", "Uhrzeit unbekannt" },
    { "Model Finder", "No position saved yet", "The model needs a GPS, and the flight controller's OSD",
      "must show the position (latitude and longitude).", "The goggles then save it by themselves in flight.",
      "Latitude", "Longitude", "Last seen", "GPS had a fix to the end", "GPS lost its fix before: the position is old",
      "Scan with your phone", "Up / Down  other flight", "Back  close", "Flight", "Time unknown" },
};

typedef struct { store st; int sel, lang; char maps[32]; } view;

static void config(view *v) {      /* key=value, only what someone set */
    v->lang = 0;
    snprintf(v->maps, sizeof v->maps, "Google Maps");
    const char *p = getenv("TG_CONFIG_FILE");
    FILE *f = p ? fopen(p, "re") : NULL;
    if (!f) return;
    char l[160];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "language=", 9)) v->lang = !strcmp(l + 9, "English");
        else if (!strncmp(l, "maps=", 5)) snprintf(v->maps, sizeof v->maps, "%s", l + 5);
    }
    fclose(f);
}

static void degrees(char *out, size_t n, int32_t v) {
    long a = labs((long)v);
    snprintf(out, n, "%s%ld.%06ld", v < 0 ? "-" : "", a / 10000000, a % 10000000 / 10);
}

static void link_for(const view *v, og_pos p, char *out, size_t n) {
    char a[24], o[24];
    degrees(a, sizeof a, p.lat);
    degrees(o, sizeof o, p.lon);
    if (!strcmp(v->maps, "Apple Maps")) snprintf(out, n, "https://maps.apple.com/?ll=%s,%s&q=Model", a, o);
    else if (!strcmp(v->maps, "OpenStreetMap")) snprintf(out, n, "https://www.openstreetmap.org/?mlat=%s&mlon=%s&zoom=18", a, o);
    else if (!strcmp(v->maps, "Geo link")) snprintf(out, n, "geo:%s,%s?q=%s,%s", a, o, a, o);
    else snprintf(out, n, "https://www.google.com/maps/search/?api=1&query=%s,%s", a, o);
}

static void draw_qr(tg_ui *ui, int x, int y, const char *text) {
    static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(10)], tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    tg_ui_rect(ui, x, y, QR, QR, 16, 0xffffffffu);
    if (!qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, 1, 10, qrcodegen_Mask_AUTO, true)) return;
    int n = qrcodegen_getSize(qr), px = QR / (n + 8), off = (QR - n * px) / 2;   /* 4 modules quiet zone */
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++)
            if (qrcodegen_getModule(qr, i, j)) tg_ui_rect(ui, x + off + i * px, y + off + j * px, px, px, 0, 0xff000000u);
}

static void draw(tg_ui *ui, void *ctx) {
    const view *v = ctx;
    const char *const *t = TEXT[v->lang];
    uint32_t ink = tg_ui_color(ui, TG_PAL_TEXT), muted = tg_ui_color(ui, TG_PAL_MUTED), accent = tg_ui_color(ui, TG_PAL_ACCENT);
    memset(tg_ui_pixels(ui), 0, (size_t)TG_UI_W * TG_UI_H * 4);
    tg_ui_rect(ui, CX, CY, CW, CH, tg_ui_corner(ui, 32), tg_ui_color(ui, TG_PAL_CARD) | 0xff000000u);
    tg_ui_outline(ui, CX, CY, CW, CH, tg_ui_corner(ui, 32), 2, tg_ui_color(ui, TG_PAL_CARD_EDGE));
    int foot = CY + CH - 40 - tg_ui_line_height(ui, TG_FONT_SMALL);
    if (!v->st.n) {
        tg_ui_text(ui, TG_FONT_TITLE, CX + 60, CY + 60, t[T_TITLE], ink);
        tg_ui_text(ui, TG_FONT_STRONG, CX + 60, CY + 220, t[T_NONE], ink);
        for (int i = 0; i < 3; i++) tg_ui_text(ui, TG_FONT_BODY, CX + 60, CY + 300 + i * 56, t[T_HELP1 + i], muted);
        tg_ui_text(ui, TG_FONT_SMALL, CX + 60, foot, t[T_BACK], muted);
        tg_ui_present(ui);
        return;
    }
    const store_entry *e = &v->st.e[v->sel];
    char s[200];
    link_for(v, e->pos, s, sizeof s);
    draw_qr(ui, CX + 50, CY + 50, s);
    int w = tg_ui_text_width(ui, TG_FONT_BODY, t[T_SCAN]);
    tg_ui_text(ui, TG_FONT_BODY, CX + 50 + (QR - w) / 2, CY + 50 + QR + 26, t[T_SCAN], ink);

    int x = CX + 50 + QR + 60, y = CY + 50;
    tg_ui_text(ui, TG_FONT_TITLE, x, y, t[T_TITLE], ink);
    snprintf(s, sizeof s, "%s %d / %d", t[T_FLIGHT], v->sel + 1, v->st.n);
    tg_ui_text(ui, TG_FONT_BODY, x, y + 70, s, accent);
    for (int i = 0; i < 2; i++) {
        tg_ui_text(ui, TG_FONT_SMALL, x, y + 160 + i * 116, t[T_LAT + i], muted);
        degrees(s, sizeof s, i ? e->pos.lon : e->pos.lat);
        tg_ui_text(ui, TG_FONT_TITLE, x, y + 194 + i * 116, s, ink);
    }
    tg_ui_text(ui, TG_FONT_SMALL, x, y + 400, t[T_TIME], muted);
    time_t when = (time_t)e->last;
    struct tm tm;
    if (e->last < 1735689600 || !localtime_r(&when, &tm)) snprintf(s, sizeof s, "%s", t[T_NOTIME]);   /* clock never set */
    else strftime(s, sizeof s, v->lang ? "%Y-%m-%d  %H:%M:%S" : "%d.%m.%Y  %H:%M:%S", &tm);
    tg_ui_text(ui, TG_FONT_STRONG, x, y + 434, s, ink);
    uint32_t dot = e->lost ? TG_UI_DOT_AMBER : TG_UI_DOT_GREEN;
    tg_ui_rect(ui, x, y + 520, 14, 14, 7, dot);
    tg_ui_text(ui, TG_FONT_SMALL, x + 28, y + 512, t[e->lost ? T_LOST : T_OK], e->lost ? dot : muted);
    if (v->st.n > 1) tg_ui_text(ui, TG_FONT_SMALL, x, foot - 40, t[T_KEYS], muted);
    tg_ui_text(ui, TG_FONT_SMALL, x, foot, t[T_BACK], muted);
    tg_ui_present(ui);
}

int main(void) {
    char path[300];
    const char *dir = getenv("TG_DATA_DIR");
    if (!dir) { fprintf(stderr, "model_finder: TG_DATA_DIR is not set\n"); return 1; }
    snprintf(path, sizeof path, "%s/" STORE_FILE, dir);
    static view v, was;
    config(&v);
    store_load(&v.st, path);
    tg_ui *ui = tg_ui_open_popup_drawn("model_finder", draw, &v);
    if (!ui) return 1;
    tg_ui_key_sounds(ui);
    tg_ui_load_palette(ui);
    draw(ui, &v);
    for (;;) {
        was = v;
        int k = tg_ui_key(ui, 1000);
        if (k == TG_UI_BACK || k == TG_UI_EXIT) break;
        store_load(&v.st, path);                        /* the model may still be sending */
        if (k == TG_UI_DOWN || k == TG_UI_RIGHT) v.sel++;
        if (k == TG_UI_UP || k == TG_UI_LEFT) v.sel--;
        if (v.sel >= v.st.n) v.sel = v.st.n - 1;
        if (v.sel < 0) v.sel = 0;
        if (memcmp(&was, &v, sizeof v)) draw(ui, &v);
    }
    tg_ui_close(ui);
    return 0;
}
