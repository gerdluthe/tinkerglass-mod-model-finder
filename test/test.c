/* Host test: messages as the three firmwares send them, then the recorder with a made-up clock. */
#include <assert.h>
#include <stdio.h>
#include "../src/store.h"

static int fails;
#define CHECK(c, name) do { int ok_ = (c); printf("%s  %s\n", ok_ ? "ok  " : "FAIL", name); fails += !ok_; } while (0)

static void put(og_state *s, int row, int col, int attr, const char *t, int64_t ms) {
    uint8_t b[80] = { 3, (uint8_t)row, (uint8_t)col, (uint8_t)attr };
    memcpy(b + 4, t, strlen(t));
    og_feed(s, b, 4 + strlen(t), ms);
}
static void clear(og_state *s) { og_feed(s, (uint8_t[]){ 2 }, 1, 0); }
static int at(const og_state *s, double lat, double lon, double m) {
    og_pos p = { (int32_t)lround(lat * 1e7), (int32_t)lround(lon * 1e7) };
    return s->have && og_metres(p, s->pos) <= m;
}
static int pair(const char *lat, const char *lon, double la, double lo, double m) {
    og_state s; og_init(&s);
    clear(&s); put(&s, 1, 2, 0, lat, 10); put(&s, 2, 2, 0, lon, 10);
    return at(&s, la, lo, m);
}

int main(int argc, char **argv) {
    og_state s;
    CHECK(pair("\x89" "52.4205123", "\x98" "9.5981234", 52.4205123, 9.5981234, .02), "Betaflight, 7 decimals");
    CHECK(pair("\x89" "-33.8567844", "\x98" "-70.0000012", -33.8567844, -70.0000012, .02), "south and west");
    CHECK(pair("\x89" "52.4205", "\x98" "9.5981", 52.4205, 9.5981, .02), "4 decimals");
    CHECK(pair("\x89" "52\x08" "25'13.8\"N", "\x98" "9\x08" "35'53.2\"E", 52.42050, 9.598111, 2), "degrees, minutes, seconds");
    CHECK(pair("\x89" "0\x08" "30'00.0\"S", "\x98" "9\x08" "00'00.0\"W", -.5, -9, .1), "S and W");
    CHECK(pair("\x03" "52.4205123", "\x04" "9.5981234", 52.4205123, 9.5981234, .02), "INAV, DJI mode");
    CHECK(pair("\x03" "5\xA3\xB5" "205123", "\x04" "\xAA\xB6" "981234", 52.4205123, 9.5981234, .02), "INAV, dot inside the digits");
    CHECK(pair("\x03" "-\xA1\xB6" "000000", "\x04" "\xAA\xB6" "981234", -.5, 9.5981234, .02), "INAV, just south of the equator");

    /* plus codes: 8FVC9G8F+6X is the example of the specification (Zurich) */
    og_init(&s); put(&s, 0, 0, 0, "\x1E\x1F" "8FVC9G8F+6X", 1);
    CHECK(at(&s, 47.3655625, 8.5249375, 1), "plus code, 10 digits");
    og_init(&s); put(&s, 0, 0, 0, "\x1E\x1F" "8FVC9G8F+6XQ", 1);
    CHECK(at(&s, 47.3655625, 8.5249375, 12), "plus code, 11 digits");
    og_init(&s); put(&s, 0, 0, 0, "\x1E\x1F" "--------+---", 1);
    CHECK(!s.have, "plus code without a fix");

    CHECK(!pair("\x89" "0.0000000", "\x98" "0.0000000", 0, 0, 1e9), "0,0 is no position");
    CHECK(!pair("\x03" "12", "\x04" " 45", 0, 0, 1e9), "throttle and signal are no position");
    CHECK(!pair("\x89" "95.0000000", "\x98" "9.5981234", 0, 0, 1e9), "latitude out of range");
    CHECK(!pair("\x89" "52.4", "\x98" "9.5981234", 0, 0, 1e9), "cut off");

    og_init(&s); clear(&s); put(&s, 5, 1, 0, "\x89" "52.4205123", 1); put(&s, 5, 20, 0, "\x98" "9.5981234", 1);
    CHECK(at(&s, 52.4205123, 9.5981234, .02), "both in one row");
    clear(&s); put(&s, 5, 1, 0, "\x89" "52.5000000", 2);
    CHECK(at(&s, 52.4205123, 9.5981234, .02), "half a frame changes nothing");
    clear(&s); put(&s, 1, 1, 0x40, "\x89" "52.4210000", 100); put(&s, 2, 1, 0x40, "\x98" "9.5981234", 100);
    CHECK(s.lost && at(&s, 52.4205123, 9.5981234, .02) && s.pos_ms == 1, "blinking: GPS lost, time stays");
    clear(&s); put(&s, 1, 1, 0, "\x89" "52.4210000", 200); put(&s, 2, 1, 0, "\x98" "9.5981234", 200);
    CHECK(!s.lost && at(&s, 52.421, 9.5981234, .02), "fix is back");
    clear(&s); put(&s, 1, 1, 0, "\x89" "12.4210000", 300); put(&s, 2, 1, 0, "\x98" "9.5981234", 300);
    clear(&s); put(&s, 1, 1, 0, "\x89" "52.4211000", 400); put(&s, 2, 1, 0, "\x98" "9.5981234", 400);
    CHECK(at(&s, 52.4211, 9.5981234, .02), "one wild value is ignored");
    for (int i = 0; i < 6; i++) { clear(&s); put(&s, 1, 1, 0, "\x89" "48.1000000", 500 + i); put(&s, 2, 1, 0, "\x98" "11.5000000", 500 + i); }
    CHECK(at(&s, 48.1, 11.5, .02), "another field is accepted");
    put(&s, 23, 60, 0, "ABCDEFGH", 900);
    og_feed(&s, (uint8_t[]){ 3, 200, 200, 0, 'x' }, 5, 900); og_feed(&s, (uint8_t[]){ 3, 1 }, 2, 900); og_feed(&s, NULL, 0, 900);
    CHECK(at(&s, 48.1, 11.5, .02), "broken messages do no harm");

    /* the recorder: 60 s of flight at 10 m/s, then silence */
    static recorder r;
    long long wall = 1798220000;
    int writes = 0;
    og_pos p = { 524205123, 95981234 };
    int64_t ms = 0;
    for (ms = 500; ms <= 60000; ms += 500) { p.lat += 450; writes += rec_step(&r, 1, p, 0, ms, ms, ms, wall + ms / 1000); }
    CHECK(writes >= 11 && writes <= 13, "one write every 5 s in flight");
    og_pos last = p;
    int64_t end = ms - 500;
    writes = 0;
    for (; ms <= 70000; ms += 500) writes += rec_step(&r, 1, p, 0, end, end, ms, wall + ms / 1000);
    CHECK(writes <= 1 && r.saved.lat == last.lat && !r.dirty, "the very last position is saved after the loss");
    CHECK(r.st.n == 1 && r.st.e[0].last == wall + 60, "with the time it was seen");
    for (ms = 300000; ms <= 300500; ms += 500) rec_step(&r, 1, p, 0, ms, ms, ms, wall + ms / 1000);
    CHECK(r.st.n == 2, "later: a new flight, the old one kept");
    for (int i = 0; i < 20; i++) store_push(&r.st, r.st.e[0]);
    CHECK(r.st.n == STORE_MAX, "ten flights at most");
    char f[300];
    snprintf(f, sizeof f, "%s/positions.txt", argc > 1 ? argv[1] : "/tmp");
    store back;
    CHECK(store_save(&r.st, f) == 0 && (store_load(&back, f), back.n == STORE_MAX) && back.e[9].pos.lat == r.st.e[9].pos.lat, "saved and read back");
    printf(fails ? "%d failed\n" : "all passed\n", fails);
    return !!fails;
}
