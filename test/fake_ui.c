/* stands in for dji_glasses: loads nothing itself, calls DisplayPortProcess like the real one */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "tg.h"
int DisplayPortProcess(void *, void *, void *);
static const char *root;
static void lg(char l, const char *c, const char *f, ...) { va_list a; va_start(a, f); printf("[%c] %s: ", l, c); vprintf(f, a); puts(""); va_end(a); }
static int path(int k, const char *m, char *o, int n) { (void)m; return snprintf(o, n, "%s/%s", root, k == TG_PATH_KIND_DATA ? "data" : "run"); }
static int send_(const char *t, int n) {
    static union { uint32_t a; uint8_t b[128]; } u;
    u.a = 0; uint32_t len = n; memcpy(u.b + 16, &len, 4); memcpy(u.b + 20, t, n);
    return DisplayPortProcess(0, u.b, 0);
}
int main(int c, char **v) {
    (void)c; root = v[1];
    int before = send_("\2", 1);                         /* before the loader called tg_mod_init */
    tg_host h = { .sdk = TG_SDK_VERSION, .mod_id = "model_finder", .log = lg, .path = path };
    int (*init)(const tg_host *) = (int (*)(const tg_host *))dlsym(RTLD_DEFAULT, "tg_mod_init");
    if (!init || init(&h)) return 1;
    int r = 0;
    for (int i = 0; i < 40; i++) {                       /* 2 s of flight, 20 Hz */
        char la[40] = { 3, 1, 2, 0 }, lo[40] = { 3, 2, 2, 0 };
        int a = 4 + sprintf(la + 4, "\x89" "52.42%05d", i), o = 4 + sprintf(lo + 4, "\x98" "9.5981234");
        send_("\2", 1); send_(la, a); r = send_(lo, o); send_("\4", 1); usleep(50000);
    }
    usleep(3500000);                                     /* the link is gone */
    printf("forwarded: first %d, last %d\n", before, r);
    return before == 101 && r == 101 + 40 * 4 - 1 ? 0 : 2;
}
