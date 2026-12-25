/*
 * store.h - the saved positions, newest first, one per line:
 *   <first seen> <last seen> <lat * 1e7> <lon * 1e7> <gps lost: 0 or 1>
 * (times: Unix seconds on the goggles' clock). hook.c writes the file, app.c reads it.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef STORE_H
#define STORE_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "osd_gps.h"

#define STORE_FILE "positions.txt"
#define STORE_MAX 10

typedef struct { long long first, last; og_pos pos; int lost; } store_entry;
typedef struct { store_entry e[STORE_MAX]; int n; } store;

static inline void store_load(store *s, const char *path) {
    s->n = 0;
    FILE *f = fopen(path, "re");
    if (!f) return;
    char line[128];
    while (s->n < STORE_MAX && fgets(line, sizeof line, f)) {
        store_entry e;
        int lat, lon;
        if (sscanf(line, "%lld %lld %d %d %d", &e.first, &e.last, &lat, &lon, &e.lost) != 5) continue;
        if (lat < -900000000 || lat > 900000000 || lon < -1800000000 || lon > 1800000000) continue;
        e.pos.lat = lat; e.pos.lon = lon;
        s->e[s->n++] = e;
    }
    fclose(f);
}

/* Whole or not at all: the goggles may lose power at any moment. 0 ok. */
static inline int store_save(const store *s, const char *path) {
    char tmp[300], buf[STORE_MAX * 80];
    int n = 0;
    for (int i = 0; i < s->n; i++)
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%lld %lld %d %d %d\n", s->e[i].first, s->e[i].last,
                      (int)s->e[i].pos.lat, (int)s->e[i].pos.lon, !!s->e[i].lost);
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.new", path) >= sizeof tmp) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    int ok = write(fd, buf, (size_t)n) == n && fsync(fd) == 0;
    if (close(fd) < 0) ok = 0;
    if (ok && rename(tmp, path) == 0) return 0;
    unlink(tmp);
    return -1;
}

static inline void store_push(store *s, store_entry e) {
    if (s->n < STORE_MAX) s->n++;
    memmove(&s->e[1], &s->e[0], (size_t)(s->n - 1) * sizeof s->e[0]);
    s->e[0] = e;
}

/* What the writer thread does, step by step, so the test can run it with its own clock. */
#define REC_QUIET_MS 2000          /* no OSD for this long: the link is gone, save what there is */
#define REC_FLIGHT_MS 60000        /* after a longer gap a new position is a new flight */
#define REC_EVERY_MS 5000
#define REC_STILL_MS 60000         /* a model at rest is written this rarely */

typedef struct {
    store st;
    int open;                      /* st.e[0] is the running flight */
    int64_t pos_ms, saved_ms;      /* of the newest entry; of the last write */
    int dirty;
    og_pos saved;
} recorder;

/* 1 when st changed and should be written now. `have`..`pos_ms` are og_state's, rx_ms the last OSD
 * message, wall the clock for people. */
static inline int rec_step(recorder *r, int have, og_pos pos, int lost, int64_t pos_ms, int64_t rx_ms,
                           int64_t ms, long long wall) {
    int fresh = 0;
    if (have && pos_ms > r->pos_ms) {
        if (!r->open || pos_ms - r->pos_ms > REC_FLIGHT_MS) {
            store_push(&r->st, (store_entry){ .first = wall });
            r->open = fresh = 1;
        }
        r->st.e[0].pos = pos;
        r->st.e[0].last = wall - (ms - pos_ms) / 1000;
        r->pos_ms = pos_ms;
        r->dirty = 1;
    }
    if (!r->open) return 0;
    if (r->st.e[0].lost != lost) { r->st.e[0].lost = lost; r->dirty = 1; }
    if (!r->dirty) return 0;
    int64_t age = ms - r->saved_ms;
    int due = fresh || ms - rx_ms >= REC_QUIET_MS || age >= REC_STILL_MS ||
              (age >= REC_EVERY_MS && og_metres(r->st.e[0].pos, r->saved) >= 2);
    if (!due) return 0;
    r->dirty = 0;
    r->saved_ms = ms;
    r->saved = r->st.e[0].pos;
    return 1;
}

#endif
