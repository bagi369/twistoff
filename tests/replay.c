// Runs recordings through the tracker and says what it made of each gesture.
//   make replay                                 reads twistoff-log.csv
//   make replay LOG=twistoff-missed-142530.csv  a file saved from the menu
//   sh tests/real_hands.sh                      239 recordings of other people

#include "../src/knob.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    double start, end;
    int frames, most, began, mistakes, lost;
    int option, button, pointing;            // frames with each of these
    float low, high, turned, moved;          // of the first two contacts
    float x0, y0, line, needed;
    float clicks, kept;                      // turned, and turned without the mistakes that were undone
    bool pair;
} Gesture;

static void add(Gesture *g, double t, const KnobTouch *c, int n, KnobHint hint, KnobOut o) {
    if (n > 0) {
        if (g->frames++ == 0) g->start = t;
        g->end = t;
        g->option += hint.asked;
        g->button += hint.pressed;
        g->pointing += hint.pointing;
        if (n > g->most) g->most = n;
        g->lost += o.ended && !o.mistake;
    }
    if (n >= 2) {
        float dx = c[1].x - c[0].x, dy = c[1].y - c[0].y, gap = hypotf(dx, dy);
        float mx = (c[0].x + c[1].x) / 2, my = (c[0].y + c[1].y) / 2, line = atan2f(dy, dx) * 180 / (float)M_PI;
        if (!g->pair) { g->pair = true; g->low = g->high = gap; g->x0 = mx; g->y0 = my; g->line = line; }
        float d = fmodf(line - g->line, 180);
        g->turned -= d > 90 ? d - 180 : d < -90 ? d + 180 : d;
        g->line = line;
        g->low = fminf(g->low, gap);
        g->high = fmaxf(g->high, gap);
        g->moved = fmaxf(g->moved, hypotf(mx - g->x0, my - g->y0));
    }
    if (o.began && g->began++ == 0) g->needed = fabsf(g->turned);
    g->clicks += o.move;
    if (o.ended) { if (o.mistake) g->mistakes++; else g->kept += fabsf(o.turned); }
}

static void report(const Gesture *g, double zero) {
    if (g->frames < 4 || !g->pair) return;
    printf("%7.2fs  %.2fs long, %d contacts, %.0f to %.0f mm apart, turned %+.0f degrees, moved %.0f mm", g->start - zero,
           g->end - g->start, g->most, g->low, g->high, g->turned, g->moved);
    if (g->option) printf(", with Option");
    if (g->button) printf(", pressed");
    if (g->pointing * 3 > g->frames) printf(", pointer moving");
    if (!g->began) printf("\n          not for the knob\n");
    else printf("\n          picked up after %.0f degrees, %+.1f clicks%s%s\n", g->needed, g->clicks,
                g->mistakes ? ", taken back because it became a swipe" : "", g->lost ? ", let go before the fingers lifted" : "");
}

int main(int argc, char *argv[]) {
    const char *path = argc > 1 ? argv[1] : "twistoff-log.csv";
    FILE *f = fopen(path, "r");
    if (!f) { printf("Cannot open %s. Make one with: make record\n", path); return 1; }

    static Knob k;
    knob_init(&k);
    Gesture g;
    memset(&g, 0, sizeof g);
    KnobTouch touches[16];
    KnobHint hint = { false, false, false };
    int n = 0, picked = 0, gestures = 0, recordings = 0, set_off = 0, changed = 0;
    bool any = false, kept = false, many = false, more = true;
    double now = -1, zero = -1;
    char line[256];
    while (more) {
        more = fgets(line, sizeof line, f) != NULL;
        int phase, contacts, option = 0, button = 0, pointing = 0;
        double time = 0;
        KnobTouch c = { 0, 0, 0, 0, 0 };
        bool next = more && !strncmp(line, "# recording", 11);
        if (more && !next) {
            float spacing, size;
            if (sscanf(line, "# cap %f %f", &spacing, &size) == 2 && k.ncaps < KNOB_MAX_CAPS)
                k.caps[k.ncaps++] = (KnobCap){ spacing, size };
            if (sscanf(line, "%d,%lf,%d,%f,%f,%f,%d,%d,%d,%d,%d", &phase, &time, &contacts, &c.x, &c.y, &c.size,
                       &c.state, &c.id, &option, &button, &pointing) < 3) continue;
        }
        if (now >= 0 && (!more || next || time != now)) {  // a whole frame is in
            if (zero < 0) zero = now;
            add(&g, now, touches, n, hint, knob_feed(&k, now, touches, n, hint));
            // Frames stop when the trackpad is empty, so a gap means that everything lifted.
            if (n == 0 || !more || next || time - now > 0.1) {
                for (int i = 1; i <= 40; i++)
                    add(&g, now + i * 0.01, NULL, 0, hint, knob_feed(&k, now + i * 0.01, NULL, 0, (KnobHint){ false, false, false }));
                if (!many) report(&g, zero);
                gestures += g.pair && g.frames >= 4;
                picked += g.began > 0;
                any |= g.began > 0;
                kept |= g.kept > 0.5f;
                memset(&g, 0, sizeof g);
            }
            n = 0;
        }
        if (next || (!more && many)) {
            set_off += any;
            changed += kept;
            any = kept = false;
            if (next) { many = true; recordings++; knob_init(&k); now = zero = -1; }
        } else if (more) {
            now = time;
            hint = (KnobHint){ option != 0, button != 0, pointing != 0 };
            if ((c.state == 3 || c.state == 4) && n < 16) touches[n++] = c;
        }
    }
    fclose(f);
    if (many) printf("%d recordings with %d two-finger gestures. %d of the recordings set the knob off, %d changed the volume for good.\n",
                     recordings, gestures, set_off, changed);
    else printf("%d of %d two-finger gestures were for the knob.\n", picked, gestures);
    return 0;
}
