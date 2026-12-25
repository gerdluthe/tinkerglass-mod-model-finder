/*
 * hook.c - runs inside dji_glasses: listens to the flight controller's OSD messages and saves the
 * last position. dji_glasses hands every DisplayPort message to DisplayPortProcess (libapp_util.so);
 * this library is preloaded before it, so the call lands here first, is read, and goes on to DJI's
 * function (or the next mod's) unchanged. That entry point and the message layout were found by
 * evan-zubov's HUD mod (see NOTICE).
 *
 * The hook only copies text and parses one row; files are written by a thread of our own.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>

#include "tg.h"
#include "tg_status.h"
#include "store.h"

TG_MOD("model_finder");

typedef struct __attribute__((packed)) {
    uint32_t msg_id;
    uint16_t dst_machine, dst_host, attrib, pad0, seq, pad1;
    uint32_t len;
    uint8_t data[];
} osd_msg;
_Static_assert(sizeof(osd_msg) == 0x14, "DJI's message header");

static const tg_host *H;
static int g_ready;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static og_state g_osd;
static int64_t g_rx_ms;            /* the last OSD message, 0: none yet */
static char g_file[256], g_status[256];

static int64_t mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

__attribute__((visibility("default"))) int DisplayPortProcess(void *client, void *msg, void *user) {
    static int (*real)(void *, void *, void *);
    int (*fn)(void *, void *, void *) = __atomic_load_n(&real, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (int (*)(void *, void *, void *))dlsym(RTLD_NEXT, "DisplayPortProcess");
        __atomic_store_n(&real, fn, __ATOMIC_RELEASE);
    }
    const osd_msg *m = msg;
    if (m && m->len && m->len <= 512 && __atomic_load_n(&g_ready, __ATOMIC_ACQUIRE)) {
        int64_t ms = mono_ms();
        pthread_mutex_lock(&g_mu);
        og_feed(&g_osd, m->data, m->len, ms);
        g_rx_ms = ms;
        pthread_mutex_unlock(&g_mu);
    }
    return fn ? fn(client, msg, user) : 0;
}

/* Home's row; written only when the state changes, run/ is on flash */
static void status(int state) {
    static const char *const text[] = {
        "tone=grey\nvalue=Waiting\ndetail=No OSD from a model yet\n",
        "tone=amber\nvalue=No GPS position\ndetail=Put latitude and longitude into the OSD\n",
        "tone=green\nvalue=Tracking\ndetail=The position is being saved\n",
        "tone=blue\nvalue=Position saved\ndetail=Open Model Finder for the QR code\n",
    };
    static int was = -1;
    if (state == was) return;
    was = state;
    char b[320];
    int n = tg_status_self(b, sizeof b);
    if (n < 0 || (size_t)n >= sizeof b || !*g_status) return;
    snprintf(b + n, sizeof b - (size_t)n, "%s", text[state]);
    if (tg_status_store(g_status, b) < 0) TG_LOG(H, TG_WARN, "cannot write %s", g_status);
}

static void *writer(void *arg) {
    (void)arg;
    static recorder r;
    int failed = 0;
    store_load(&r.st, g_file);
    for (;;) {
        nanosleep(&(struct timespec){ .tv_nsec = 500000000 }, NULL);
        pthread_mutex_lock(&g_mu);
        int have = g_osd.have, lost = g_osd.lost;
        og_pos pos = g_osd.pos;
        int64_t pos_ms = g_osd.pos_ms, rx = g_rx_ms;
        pthread_mutex_unlock(&g_mu);
        int64_t ms = mono_ms();
        int live = rx && ms - rx < REC_QUIET_MS, flights = r.st.n;
        if (rec_step(&r, have, pos, lost, pos_ms, rx, ms, (long long)time(NULL))) {
            int bad = store_save(&r.st, g_file) < 0;
            if (bad && !failed) TG_LOG(H, TG_ERROR, "cannot save %s: %s", g_file, strerror(errno));
            if (bad) r.dirty = 1;
            failed = bad;
            if (!bad && r.st.n != flights) TG_LOG(H, TG_INFO, "first position of this flight saved");
        }
        status(live ? (r.open && !lost && ms - pos_ms < 5000 ? 2 : r.open ? 3 : 1) : r.st.n ? 3 : 0);
    }
    return NULL;
}

__attribute__((visibility("default"))) int tg_mod_init(const tg_host *host) {
    H = host;
    char dir[200];
    og_init(&g_osd);
    if (H->path(TG_PATH_KIND_DATA, NULL, dir, sizeof dir) < 0) {
        TG_LOG(H, TG_ERROR, "no data folder");
        return -1;
    }
    mkdir(dir, 0755);
    snprintf(g_file, sizeof g_file, "%s/" STORE_FILE, dir);
    if (H->path(TG_PATH_KIND_RUN, NULL, dir, sizeof dir) > 0) snprintf(g_status, sizeof g_status, "%s/" TG_HOME_STATUS, dir);
    pthread_t t;
    if (pthread_create(&t, NULL, writer, NULL) != 0) {
        TG_LOG(H, TG_ERROR, "no thread");
        return -1;
    }
    pthread_detach(t);
    __atomic_store_n(&g_ready, 1, __ATOMIC_RELEASE);
    if (!dlsym(RTLD_NEXT, "DisplayPortProcess")) TG_LOG(H, TG_WARN, "DisplayPortProcess not found: no OSD to read on this firmware");
    else TG_LOG(H, TG_INFO, "ready");
    return 0;
}
