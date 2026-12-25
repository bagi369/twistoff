// Drives the tracker with simulated trackpad frames: hands that wobble, drift,
// spread and hesitate, feet that flicker, and a sensor that is never quite sure.
//
// Simulated hands cannot prove that yours will work. See real_hands.sh for
// recordings of real ones, and `make record` and `make replay` for your own.

#include "../src/knob.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;
#define CHECK(ok, ...) do { checks++; if (!(ok)) { failures++; \
    printf("FAIL %s:%d  ", __func__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static double frand(void) { return rand() / (double)RAND_MAX; }
static double gauss(void) { return sqrt(-2 * log(frand() + 1e-12)) * cos(2 * M_PI * frand()); }
static double between(double a, double b) { return a + (b - a) * frand(); }
static double either(double a) { return frand() < 0.5 ? a : -a; }
static double ease(double u) { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * u * (10 - 15 * u + 6 * u * u); }

static const double DT = 1 / 120.0;
static const KnobHint NOTHING = { false, false, false }, ASKED = { true, false, false },
                      PRESSED = { false, true, false }, POINTING = { false, false, true };

typedef struct {
    Knob k;
    double t, noise, flicker;   // flicker: chance per frame that a foot vanishes
    double gone_until[2];
    int clicks, changes, began, ended, mistakes, cap;
    double turned;              // clicks, in fractions, over every time it was held
    bool held, sure;
} Sim;

static Sim sim(double noise, double flicker) {
    Sim s;
    memset(&s, 0, sizeof s);
    knob_init(&s.k);
    s.t = 100;
    s.noise = noise;
    s.flicker = flicker;
    s.cap = -9;
    return s;
}

static void learned(Sim *s, double spacing) { s->k.caps[s->k.ncaps++] = (KnobCap){ (float)spacing, 0.5f }; }

static void step(Sim *s, const KnobTouch *t, int n, KnobHint hint) {
    KnobOut o = knob_feed(&s->k, s->t, t, n, hint);
    s->t += DT;
    s->clicks += o.clicks;
    s->changes += abs(o.clicks);
    s->turned += o.move;
    s->began += o.began;
    s->ended += o.ended;
    s->mistakes += o.mistake;
    if (o.began) s->cap = o.cap;
    s->held = o.held;
    s->sure = o.sure;
}

static void lift(Sim *s, double seconds) {
    for (int i = 0; i < seconds / DT; i++) step(s, NULL, 0, NOTHING);
}

// ---- Bottle caps ----

// Two feet around (60, 40), on a line at `deg` (clockwise), and maybe a knuckle resting nearby.
static void feet(Sim *s, double spacing, double deg, bool knuckle) {
    KnobTouch out[3];
    int n = 0;
    for (int f = 0; f < 2; f++) {
        if (s->t < s->gone_until[f]) continue;
        if (frand() < s->flicker) { s->gone_until[f] = s->t + 0.01 + frand() * 0.05; continue; }
        double a = -deg * M_PI / 180 + f * M_PI;
        out[n++] = (KnobTouch){ (float)(60 + cos(a) * spacing / 2 + gauss() * s->noise),
                                (float)(40 + sin(a) * spacing / 2 + gauss() * s->noise),
                                (float)(0.5 * (1 + gauss() * 0.05)), 4, f + 1 };
    }
    if (knuckle) out[n++] = (KnobTouch){ 98, 20, 1.3f, 4, 9 };
    if (n == 2 && !knuckle && frand() < 0.1) { KnobTouch t = out[0]; out[0] = out[1]; out[1] = t; }
    step(s, out, n, NOTHING);
}

static void turn_cap(Sim *s, double spacing, double from, double to, double speed, bool knuckle) {
    int frames = (int)(fabs(to - from) / speed / DT);
    for (int i = 0; i <= frames; i++) feet(s, spacing, from + (to - from) * i / frames, knuckle);
}
static void rest_cap(Sim *s, double spacing, double deg, double seconds, bool knuckle) {
    for (int i = 0; i < seconds / DT; i++) feet(s, spacing, deg, knuckle);
}

static void cap_counts_clicks(void) {
    double speeds[] = { 20, 90, 360, 720 };
    for (int v = 0; v < 4; v++) for (int start = 0; start < 180; start += 15) for (int dir = -1; dir <= 1; dir += 2) {
        Sim s = sim(0.05, 0);
        learned(&s, 23);
        turn_cap(&s, 23, start, start + dir * 360, speeds[v], false);
        rest_cap(&s, 23, start + dir * 360, 0.2, false);
        CHECK(s.began == 1 && s.cap == 0, "speed %g start %d: began %d, cap %d", speeds[v], start, s.began, s.cap);
        CHECK(abs(s.clicks - dir * 21) <= 1, "speed %g start %d dir %d: %d clicks", speeds[v], start, dir, s.clicks);
        CHECK(fabs(s.turned - dir * 21) < 0.2, "speed %g start %d: %.2f clicks turned", speeds[v], start, s.turned);
        lift(&s, 0.5);
        CHECK(s.ended == 1 && !s.held, "did not let go");
    }
}

static void cap_comes_back_to_where_it_started(void) {
    for (int i = 0; i < 50; i++) {
        Sim s = sim(0.05, 0.01);
        learned(&s, 23);
        turn_cap(&s, 23, 0, 200, 200, false);
        turn_cap(&s, 23, 200, 0, 200, false);
        rest_cap(&s, 23, 0, 0.2, false);
        CHECK(abs(s.clicks) <= 1, "%d clicks left over", s.clicks);
    }
}

static void cap_does_not_chatter_at_rest(void) {
    for (int i = 0; i < 200; i++) {
        Sim s = sim(0.08, 0);
        learned(&s, 23);
        double end = between(40, 100);
        turn_cap(&s, 23, 0, end, 150, false);
        rest_cap(&s, 23, end, 0.2, false);
        int changes = s.changes;  // one late click is fine, going back and forth is not
        rest_cap(&s, 23, end, 1.5, false);
        CHECK(s.changes - changes <= 1, "resting at %.1f clicked %d times", end, s.changes - changes);
    }
}

static void cap_survives_flickering_feet(void) {
    for (int i = 0; i < 100; i++) {
        Sim s = sim(0.05, 0.03);
        learned(&s, 23);
        turn_cap(&s, 23, 0, 360, 180, false);
        rest_cap(&s, 23, 360, 0.3, false);
        CHECK(s.began == 1 && s.ended == 0, "began %d ended %d", s.began, s.ended);
        CHECK(abs(s.clicks - 21) <= 2, "%d clicks", s.clicks);
    }
}

static void unlearned_cap_turns_too(void) {
    int good = 0;
    for (int i = 0; i < 200; i++) {
        Sim s = sim(0.05, 0.01);
        double turn = either(between(60, 200)), from = between(0, 180);
        rest_cap(&s, 23, from, 0.3, false);
        turn_cap(&s, 23, from, from + turn, 120, false);
        rest_cap(&s, 23, from + turn, 0.2, false);
        good += s.cap == -1 && s.turned * turn > 0 && fabs(s.turned - turn / 11.5) < 0.2 * fabs(turn / 11.5);
    }
    CHECK(good >= 190, "followed %d of 200", good);
}

static void picks_up_a_learned_cap_when_dropped(void) {
    Sim s = sim(0.05, 0);
    learned(&s, 23);
    learned(&s, 30);
    rest_cap(&s, 30, 70, 0.4, false);
    CHECK(s.held && s.cap == 1, "held %d cap %d", s.held, s.cap);
    CHECK(s.clicks == 0, "%d clicks before turning", s.clicks);
    lift(&s, 0.5);
    rest_cap(&s, 23, 10, 0.4, false);
    CHECK(s.held && s.cap == 0, "held %d cap %d", s.held, s.cap);
}

static void lets_go_of_a_cap_left_lying(void) {
    Sim s = sim(0.05, 0);
    learned(&s, 23);
    rest_cap(&s, 23, 0, 0.5, false);
    CHECK(s.held, "not picked up");
    rest_cap(&s, 23, 0, 20, false);
    CHECK(!s.held && s.began == 1 && s.ended == 1, "held %d began %d ended %d", s.held, s.began, s.ended);
    turn_cap(&s, 23, 0, 90, 90, false);
    rest_cap(&s, 23, 90, 0.2, false);
    CHECK(s.held && s.cap == 0 && abs(s.clicks - 5) <= 1, "held %d cap %d, %d clicks after coming back", s.held, s.cap, s.clicks);
}

static void tells_caps_apart(void) {
    int wrong = 0, missed = 0;
    for (int i = 0; i < 400; i++) {
        Sim s = sim(0.1, 0.01);
        learned(&s, 21);
        learned(&s, 23.5);
        learned(&s, 26);
        int which = i % 3;
        rest_cap(&s, s.k.caps[which].spacing, frand() * 180, 0.5, false);
        if (s.cap == -9) missed++;
        else if (s.cap != which) wrong++;
    }
    CHECK(wrong == 0, "%d of 400 taken for another cap", wrong);
    CHECK(missed <= 8, "%d of 400 not picked up within half a second", missed);
}

static void cap_ignores_a_resting_knuckle(void) {
    Sim s = sim(0.05, 0);
    learned(&s, 23);
    rest_cap(&s, 23, 0, 0.4, true);
    turn_cap(&s, 23, 0, 180, 180, true);
    rest_cap(&s, 23, 180, 0.2, true);
    CHECK(s.held && s.cap == 0 && abs(s.clicks - 10) <= 1, "held %d cap %d, %d clicks", s.held, s.cap, s.clicks);
}

// ---- Turning with bare fingers ----

typedef struct {
    const char *name;
    double gap[2], pivot[2];    // mm apart; 0 turns round the middle, 1 round the first finger
    double speed[2], turn[2];   // degrees a second, degrees
    int extra;                  // 1: a third finger, 2: a palm lying on the trackpad
    double land, wait, drift;   // up to this many seconds between fingers and before turning; mm
    double least;               // percent that has to work
    bool low;                   // the thumb is near the front edge
} Habit;

static const Habit kHabits[] = {
    { "thumb and finger, tidy",         { 40, 75 }, { 0, 0.3 },   { 60, 200 },  { 40, 90 }, 0, 0.10, 0.20, 2, 98, false },
    { "thumb and finger, messy",        { 35, 80 }, { 0, 1 },     { 40, 300 },  { 30, 90 }, 0, 0.30, 0.50, 4, 95, false },
    { "round the thumb",                { 40, 75 }, { 0.9, 1.1 }, { 40, 300 },  { 30, 90 }, 0, 0.30, 0.50, 3, 90, false },
    { "index and middle finger",        { 17, 32 }, { 0, 1 },     { 40, 250 },  { 25, 70 }, 0, 0.15, 0.40, 3, 93, false },
    { "small and slow, 15 to 35 degrees", { 30, 75 }, { 0, 1 },   { 25, 90 },   { 15, 35 }, 0, 0.30, 0.80, 2, 88, false },
    { "a quick flick",                  { 30, 75 }, { 0, 1 },     { 300, 600 }, { 30, 80 }, 0, 0.10, 0.05, 4, 95, false },
    { "the whole hand drifts",          { 30, 80 }, { 0, 1 },     { 60, 300 },  { 40, 90 }, 0, 0.30, 0.50, 9, 93, false },
    { "three fingers",                  { 40, 75 }, { 0, 0.8 },   { 40, 300 },  { 30, 90 }, 1, 0.20, 0.40, 3, 90, false },
    { "a palm on the trackpad",         { 35, 75 }, { 0, 1 },     { 40, 300 },  { 30, 90 }, 2, 0.30, 0.50, 4, 86, false },
    { "fingers land one by one",        { 35, 75 }, { 0, 1 },     { 40, 300 },  { 30, 90 }, 0, 0.90, 0.50, 3, 86, false },
    { "thumb near the front edge",      { 40, 75 }, { 0, 1 },     { 40, 300 },  { 30, 90 }, 0, 0.20, 0.50, 3, 95, true },
};

typedef struct { bool worked; double followed; } Turned;

static Turned turn_fingers(const Habit *h, bool pointing) {
    Sim s = sim(0, 0);
    double gap = between(h->gap[0], h->gap[1]), line = between(0, 360) * M_PI / 180, spread = gauss() * 0.13;
    double turn = either(between(h->turn[0], h->turn[1])), time = 1.875 * fabs(turn) / between(h->speed[0], h->speed[1]);
    double land = frand() * h->land, wait = frand() * h->wait, dx = gauss() * h->drift, dy = gauss() * h->drift;
    double wobble = gauss() * 0.8, wf = between(1, 3), wp = between(0, 6);
    double pivot = either(between(h->pivot[0], h->pivot[1])) * gap / 2, aside = gauss() * 0.25 * gap / 2;
    double wx[3] = { 0 }, wy[3] = { 0 }, sx[3], sy[3], ex = between(-0.7, 0.7) * gap / 2, ey = between(0.45, 1) * gap / 2;
    for (int f = 0; f < 3; f++) { sx[f] = gauss() * 0.8; sy[f] = gauss() * 0.8; }
    int first = rand() % 2;
    double cx = 65, cy = 40;
    if (h->low) {              // the first finger is a thumb, the other reaches up and away from it
        line = between(20, 80) * M_PI / 180;
        if (frand() < 0.3) line = M_PI - line;
        pivot = -fabs(pivot);
        cx = between(45, 75) + cos(line) * gap / 2;
        cy = between(1, 22) + sin(line) * gap / 2;
    }
    double end = land + wait + time + between(0.05, 0.4), early = frand() < 0.5 ? between(0, 0.08) : 0;
    double px = cos(line) * pivot - sin(line) * aside, py = sin(line) * pivot + cos(line) * aside;
    bool lost = false;
    for (double at = 0; at < end + early; at += DT) {
        double e = ease((at - land - wait) / time), a = -turn * e * M_PI / 180, grow = 1 + spread * e;
        double ox = dx * e + wobble * sin(wf * at * 6 + wp) * 0.4, oy = dy * e + wobble * cos(wf * at * 5 + wp) * 0.4;
        KnobTouch t[4];
        int n = 0;
        for (int f = 0; f < (h->extra == 1 ? 3 : 2); f++) {
            if (f < 2 && f != first && at < land) continue;
            if (f == 2 && at < land * 0.7) continue;
            if (f == first && at > end) continue;              // one finger leaves before the other
            double u = (f == 2 ? ex : f ? gap / 2 : -gap / 2) * grow, v = (f == 2 ? ey : 0) * grow;
            double x = cos(line) * u - sin(line) * v - px, y = sin(line) * u + cos(line) * v - py;
            double settle = exp(-(at - (f == first ? 0 : land)) / 0.05);
            wx[f] += (gauss() * 0.35 - wx[f]) * 0.12;
            wy[f] += (gauss() * 0.35 - wy[f]) * 0.12;
            t[n++] = (KnobTouch){ (float)(cx + px + cos(a) * x - sin(a) * y + ox + wx[f] + sx[f] * settle + gauss() * 0.04),
                                  (float)(cy + py + sin(a) * x + cos(a) * y + oy + wy[f] + sy[f] * settle + gauss() * 0.04),
                                  1, 4, f + 1 };
        }
        if (h->extra == 2) t[n++] = (KnobTouch){ (float)(line > M_PI ? 135 : -5 + gauss() * 0.05), (float)(8 + gauss() * 0.05), 2, 4, 9 };
        int ended = s.ended;
        step(&s, t, n, pointing && at > land + wait + 0.03 ? POINTING : NOTHING);
        if (s.ended > ended && at < end - 0.02) lost = true;
    }
    lift(&s, 0.4);
    double share = s.turned * 11.5 / turn;
    return (Turned){ s.began > 0 && !lost, fmin(1, fmax(0, share)) };
}

static void follows_turning_fingers(void) {
    int N = 1000, habits = sizeof kHabits / sizeof *kHabits;
    double all[2] = { 0, 0 };
    printf("Turning two fingers, with nothing asked:       works  counts   while the pointer moves\n");
    for (int h = 0; h < habits; h++) {
        double worked[2] = { 0, 0 }, followed[2] = { 0, 0 };
        for (int pointing = 0; pointing < 2; pointing++) {
            for (int i = 0; i < N; i++) {
                Turned r = turn_fingers(&kHabits[h], pointing);
                worked[pointing] += 100.0 * r.worked / N;
                followed[pointing] += 100 * r.followed / N;
            }
            all[pointing] += worked[pointing] / habits;
        }
        printf("  %-42s %5.0f%%  %5.0f%%  %8.0f%%  %5.0f%%\n", kHabits[h].name, worked[0], followed[0], worked[1], followed[1]);
        CHECK(worked[0] >= kHabits[h].least, "%s: only %.1f%%", kHabits[h].name, worked[0]);
        CHECK(worked[1] >= kHabits[h].least - 20, "%s: only %.1f%% while the pointer moves", kHabits[h].name, worked[1]);
    }
    printf("  %-42s %6.1f%%  %17.1f%%\n", "all together", all[0], all[1]);
}

// ---- When it is asked for ----

typedef struct { double x[2], y[2], sx, sy; } Tremor;

static void fingers(Sim *s, Tremor *w, double x, double y, double gap, double deg, KnobHint hint) {
    KnobTouch t[2];
    double a = -deg * M_PI / 180;
    w->sx += (gauss() * 0.25 - w->sx) * 0.03;  // the hand sways...
    w->sy += (gauss() * 0.25 - w->sy) * 0.03;
    for (int f = 0; f < 2; f++) {              // ...and each finger trembles
        w->x[f] += (gauss() * 0.2 - w->x[f]) * 0.15;
        w->y[f] += (gauss() * 0.2 - w->y[f]) * 0.15;
        double side = f ? 1 : -1;
        t[f] = (KnobTouch){ (float)(x + w->sx + side * cos(a) * gap / 2 + w->x[f] + gauss() * 0.03),
                            (float)(y + w->sy + side * sin(a) * gap / 2 + w->y[f] + gauss() * 0.03), 1, 4, f + 1 };
    }
    step(s, t, 2, hint);
}

static void follows_swipes_when_asked(void) {
    struct { double mm_per_second; double off; } speeds[] = { { 2, 0.3 }, { 4, 0.2 }, { 10, 0.12 }, { 40, 0.1 }, { 150, 0.1 }, { 500, 0.1 } };
    printf("Swiping with Option held:\n");
    for (int v = 0; v < 6; v++) {
        int right = 0, N = 500;
        double share = 0;
        for (int i = 0; i < N; i++) {
            Sim s = sim(0, 0);
            Tremor w = { 0 };
            double speed = speeds[v].mm_per_second, length = fmin(between(15, 45), speed * 8), time = length / speed;
            double gap = between(16, 40), deg = between(-40, 40), dir = rand() % 4 * M_PI / 2 + between(-0.5, 0.5);
            for (double at = 0; at < time + 0.2; at += DT) {
                double u = (at - 0.1) / time, go = length * (u < 0 ? 0 : u > 1 ? 1 : u);
                fingers(&s, &w, 65 + go * cos(dir), 40 + go * sin(dir), gap, deg, ASKED);
            }
            lift(&s, 0.3);
            double way = fabs(cos(dir)) > fabs(sin(dir)) ? cos(dir) : sin(dir);
            double got = s.turned * (way > 0 ? 1 : -1) / (length / 4.5);
            right += s.began == 1 && s.ended == 1 && got > 0.3;
            share += got / N;
        }
        printf("  at %3.0f mm/s: %5.1f%% go the right way, %3.0f%% of the distance counts\n",
               speeds[v].mm_per_second, 100.0 * right / N, 100 * share);
        CHECK(right >= N * 0.98, "at %g mm/s only %d of %d", speeds[v].mm_per_second, right, N);
        CHECK(fabs(share - 1) < speeds[v].off, "at %g mm/s %.2f of the distance", speeds[v].mm_per_second, share);
    }
}

static void follows_circles_and_turns_when_asked(void) {
    int N = 1000, circles = 0, back = 0, turns = 0;
    for (int i = 0; i < N; i++) {
        Sim s = sim(0, 0);
        Tremor w = { 0 };
        double r = between(9, 24), from = between(0, 2 * M_PI), rounds = either(between(0.8, 2)), time = fabs(rounds);
        for (double at = 0; at < time; at += DT) {
            double a = from - 2 * M_PI * rounds * ease(at / time);
            fingers(&s, &w, 65 + r * cos(a), 40 + r * sin(a), 25, 10, ASKED);
        }
        circles += s.turned * rounds > 0 && fabs(s.turned) > 0.5 * 2 * M_PI * r * fabs(rounds) / 4.5;

        s = sim(0, 0);
        double dir = between(0, 2 * M_PI), length = between(20, 45), peak = 0;
        for (double at = 0; at < 1; at += DT) {
            double go = length * (ease(at * 2) - ease(at * 2 - 1));
            fingers(&s, &w, 65 + go * cos(dir), 40 + go * sin(dir), 25, 10, ASKED);
            peak = fmax(peak, fabs(s.turned));
        }
        lift(&s, 0.3);
        back += peak > 0.7 * length / 4.5 && fabs(s.turned) < 0.15 * peak + 0.3;

        s = sim(0, 0);
        double turn = either(between(35, 90)), gap = between(16, 60);
        for (double at = 0; at < 0.7; at += DT) fingers(&s, &w, 65, 40, gap, turn * ease(at / 0.6), ASKED);
        lift(&s, 0.3);
        turns += fabs(s.turned - turn / 11.5) < 0.25 * fabs(turn / 11.5) + 0.3;
    }
    printf("  circles %.1f%%, there and back %.1f%%, turning %.1f%%\n", 100.0 * circles / N, 100.0 * back / N, 100.0 * turns / N);
    CHECK(circles >= N * 0.95 && back >= N * 0.97 && turns >= N * 0.97, "%d, %d and %d of %d", circles, back, turns, N);
}

static void waits_for_movement_when_asked(void) {
    for (int i = 0; i < 100; i++) {
        Sim s = sim(0, 0);
        Tremor w = { 0 };
        for (double at = 0; at < 3; at += DT) fingers(&s, &w, 65, 40, 24, 5, ASKED);
        CHECK(s.held && s.turned == 0, "held %d, %.2f clicks from resting fingers", s.held, s.turned);
    }
    // A two-finger click with Option held is left alone, and does not end anything.
    KnobHint both = { true, true, false };
    Sim s = sim(0, 0);
    Tremor w = { 0 };
    for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 24, 5, at > 0.2 && at < 0.3 ? both : ASKED);
    CHECK(s.held && !s.sure && s.turned == 0, "held %d sure %d turned %.2f after a click", s.held, s.sure, s.turned);
    // Pressing while swiping is fine.
    for (double at = 0; at < 0.6; at += DT) fingers(&s, &w, 65 + 45 * ease(at / 0.5), 40, 24, 5, both);
    CHECK(s.held && s.sure && fabs(s.turned - 10) < 1, "%.1f clicks from a pressed swipe", s.turned);
    // One finger pressing while the other moves is a drag.
    s = sim(0, 0);
    for (double at = 0; at < 0.6; at += DT) {
        KnobTouch t[2] = { { 50, 10, 1, 4, 1 }, { (float)(60 + 50 * ease(at / 0.5)), 45, 1, 4, 2 } };
        step(&s, t, 2, both);
    }
    CHECK(!s.held && s.turned == 0, "dragging with Option held: held %d, %.1f clicks", s.held, s.turned);
}

static void one_finger_is_never_enough(void) {
    Sim s = sim(0, 0);
    for (int i = 0; i < 600; i++) {
        KnobTouch t = { (float)(65 + 40 * sin(i * 0.05)), (float)(40 + 20 * cos(i * 0.03)), 1, 4, 1 };
        step(&s, &t, 1, ASKED);
    }
    CHECK(s.began == 0, "one finger was taken for a swipe");
}

// ---- Everything else a trackpad is for ----

enum { SCROLL, BACK_AND_FORTH, ARC, PINCH, PINCH_THUMB_STILL, RESTING, POINT_THUMB_RESTING, KINDS };
static const char *const kKinds[] = { "scrolling", "scrolling up and down", "scrolling in an arc", "pinching",
                                      "pinching, thumb still", "resting fingers", "pointing, thumb resting" };

static Sim everyday(int kind, bool cap) {
    Sim s = sim(0, 0);
    Tremor w = { 0 };
    if (cap) learned(&s, 23);
    double dir = between(0, 2 * M_PI), reach = between(15, 70), time = between(0.15, 0.9);
    if (kind == POINT_THUMB_RESTING) {
        KnobTouch t[2] = { { (float)between(35, 70), (float)between(4, 18), 1.4f, 4, 1 }, { 0, 0, 1, 4, 2 } };
        for (double at = 0, end = between(0.3, 2); at < end; at += DT) step(&s, t, 1, NOTHING);
        for (int stroke = 0; stroke < 3; stroke++) {
            double x = t[0].x + between(-10, 45), y = t[0].y + between(25, 50), bend = gauss() * 0.5;
            t[1].id++;
            for (double at = 0; at < time; at += DT) {
                double e = ease(at / time);
                t[1].x = (float)(x + reach * e * cos(dir + bend * e));
                t[1].y = (float)(y + reach * e * sin(dir + bend * e));
                step(&s, t, 2, at > 0.03 ? POINTING : NOTHING);
            }
            dir = between(0, 2 * M_PI);
            for (double at = 0, end = between(0.05, 0.4); at < end; at += DT) step(&s, t, 1, NOTHING);
        }
        return s;
    }
    bool pinching = kind == PINCH || kind == PINCH_THUMB_STILL;
    double gap = pinching ? between(18, 70) : between(15, 35), line = between(-40, 40);
    double spread = between(12, 38) * (gap > 45 ? -1 : 1), turn = gauss() * (pinching ? 12 : 7);
    double radius = either(between(110, 200)), wait = frand() < 0.5 ? between(0, 0.4) : 0;
    for (double at = 0; at < wait + time * (kind == BACK_AND_FORTH ? 3 : 1) + 0.1; at += DT) {
        double u = (at - wait) / time, e = ease(u), x = 65, y = 45, g = gap, deg = line;
        double along = kind == BACK_AND_FORTH ? ease(u) - ease(u - 1) + ease(u - 2) : e;
        if (kind == SCROLL || kind == BACK_AND_FORTH) {
            x += cos(dir) * reach * along;
            y += sin(dir) * reach * along;
            deg += turn * e;
        } else if (kind == ARC) {
            double a = reach / radius * e;
            x += radius * sin(a);
            y += fabs(radius) * (cos(a) - 1);
            deg -= a * 180 / M_PI;
        } else if (pinching) {
            g += spread * e;
            deg += turn * e;
            if (kind == PINCH_THUMB_STILL) {
                x += spread / 2 * e * cos(-line * M_PI / 180);
                y += spread / 2 * e * sin(-line * M_PI / 180);
            }
        } else {
            x += 1.5 * e * cos(dir);
            y += 1.5 * e * sin(dir);
        }
        fingers(&s, &w, x, y, g, deg, NOTHING);
    }
    lift(&s, 0.2);
    return s;
}

static void leaves_everyday_gestures_alone(void) {
    int N = 1500;
    printf("Taken for a turn by mistake:\n");
    for (int kind = 0; kind < KINDS; kind++) {
        double wrong[2];
        for (int cap = 0; cap < 2; cap++) {
            int began = 0;
            for (int i = 0; i < N; i++) began += everyday(kind, cap).began > 0;
            wrong[cap] = 100.0 * began / N;
        }
        printf("  %-24s %5.2f%%, with a learned cap %5.2f%%\n", kKinds[kind], wrong[0], wrong[1]);
        CHECK(wrong[0] <= 3 && wrong[1] <= 3, "%s: %.2f%% and %.2f%%", kKinds[kind], wrong[0], wrong[1]);
    }
}

static void lets_go_when_it_was_a_swipe_after_all(void) {
    int let_go = 0, mistakes = 0, N = 500;
    for (int i = 0; i < N; i++) {
        Sim s = sim(0, 0);
        Tremor w = { 0 };
        double turn = either(between(10, 14)), dir = between(0, 2 * M_PI);
        for (double at = 0; at < 0.9; at += DT) {
            double go = 60 * ease((at - 0.25) / 0.5);
            fingers(&s, &w, 65 + go * cos(dir), 40 + go * sin(dir), 45, turn * ease(at / 0.2), NOTHING);
            if (s.began && !s.held) break;
        }
        let_go += s.began == 0 || !s.held;
        mistakes += s.began == s.mistakes;
    }
    CHECK(let_go >= N * 0.98, "kept hold of %d swipes of %d", N - let_go, N);
    CHECK(mistakes >= N * 0.95, "%d of %d reported as mistakes", mistakes, N);

    // A real turn that ends in a swipe was meant. It is let go, but not undone.
    Sim s = sim(0, 0);
    Tremor w = { 0 };
    for (double at = 0; at < 1.2; at += DT)
        fingers(&s, &w, 65 + 60 * ease((at - 0.6) / 0.5), 40, 45, 80 * ease(at / 0.5), NOTHING);
    CHECK(s.ended == 1 && s.mistakes == 0 && s.turned > 5, "ended %d mistakes %d, %.1f clicks", s.ended, s.mistakes, s.turned);
}

static void tells_pressing_from_dragging(void) {
    int turned = 0, dragged = 0, N = 300;
    for (int i = 0; i < N; i++) {
        Sim s = sim(0, 0);
        Tremor w = { 0 };
        double turn = either(between(45, 90)), gap = between(30, 70), deg = between(-60, 60);
        for (double at = 0; at < 0.6; at += DT) fingers(&s, &w, 65, 40, gap, deg + turn * ease(at / 0.5), PRESSED);
        turned += s.began == 1 && s.turned * turn > 0;

        s = sim(0, 0);
        double x = between(40, 70), y = between(5, 25), dir = between(0, 2 * M_PI), length = between(20, 60);
        for (double at = 0; at < 0.6; at += DT) {
            double go = length * ease(at / 0.5);
            KnobTouch t[2] = { { (float)(x + gauss() * 0.05), (float)(y + gauss() * 0.05), 1.5f, 4, 1 },
                               { (float)(x + 25 + go * cos(dir)), (float)(y + 35 + go * sin(dir)), 1, 4, 2 } };
            step(&s, t, 2, PRESSED);
        }
        dragged += s.began;
    }
    CHECK(turned >= N * 0.95, "only %d of %d pressed turns worked", turned, N);
    CHECK(dragged == 0, "%d of %d drags were taken for a turn", dragged, N);
}

// Turn, lift one finger, and go on pointing with the other. The pointer must not stay frozen.
static void lets_go_when_one_finger_lifts(void) {
    for (int asked = 0; asked < 2; asked++) {
        Sim s = sim(0, 0);
        Tremor w = { 0 };
        for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 45, 60 * ease(at / 0.4), asked ? ASKED : NOTHING);
        CHECK(s.held, "not picked up");
        double turned = s.turned;
        for (double at = 0; at < 0.15; at += DT) {
            KnobTouch t = { (float)(87 + 100 * at), 40, 1, 4, 2 };
            step(&s, &t, 1, NOTHING);
        }
        CHECK(!s.held && fabs(s.turned - turned) < 0.5, "held %d after one finger lifted, %.1f more clicks", s.held, s.turned - turned);
    }
}

// Turning on by lifting only the finger, or everything, and taking a new grip.
static void can_be_turned_again_and_again(void) {
    for (int whole = 0; whole < 2; whole++) {
        int good = 0, N = 400;
        for (int i = 0; i < N; i++) {
            Sim s = sim(0, 0);
            double gap = between(40, 65), line = between(40, 100), turn = either(between(35, 60)), time = between(0.25, 0.5);
            double x = between(45, 75), y = between(12, 25), away = between(0.12, 0.35);
            int id = 2;
            for (int grip = 0; grip < 3; grip++) {
                for (double at = 0; at < time + 0.1; at += DT) {
                    double a = (line - turn * ease(at / time)) * M_PI / 180;
                    KnobTouch t[2] = { { (float)(x + gauss() * 0.1), (float)(y + gauss() * 0.1), 1, 4, whole ? 100 + grip : 1 },
                                       { (float)(x + gap * cos(a) + gauss() * 0.05), (float)(y + gap * sin(a) + gauss() * 0.05), 1, 4, id } };
                    step(&s, t, 2, NOTHING);
                }
                KnobTouch thumb = { (float)x, (float)y, 1, 4, 1 };
                for (double at = 0; at < away; at += DT) step(&s, &thumb, whole ? 0 : 1, NOTHING);
                id++;
            }
            good += fabs(s.turned * 11.5 / turn - 3) < 0.6;
        }
        printf("  three turns in a row, %-28s %.1f%%\n", whole ? "lifting the hand between:" : "lifting one finger between:", 100.0 * good / N);
        CHECK(good >= N * 0.9, "only %d of %d", good, N);
    }
}

static void swipes_past_a_palm_when_asked(void) {
    int good = 0, N = 400;
    for (int i = 0; i < N; i++) {
        Sim s = sim(0, 0);
        double dir = rand() % 4 * M_PI / 2 + between(-0.4, 0.4), length = between(20, 45), px = either(60) + 65;
        double wx[2] = { 0 }, wy[2] = { 0 };
        for (double at = 0; at < 0.8; at += DT) {
            double go = length * ease((at - 0.1) / 0.6);
            KnobTouch t[3] = { { (float)(px + gauss() * 0.05), (float)(12 + gauss() * 0.05), 2.5f, 4, 9 } };
            for (int f = 0; f < 2; f++) {
                wx[f] += (gauss() * 0.2 - wx[f]) * 0.15;
                wy[f] += (gauss() * 0.2 - wy[f]) * 0.15;
                t[f + 1] = (KnobTouch){ (float)(55 + 22 * f + go * cos(dir) + wx[f]), (float)(40 + 4 * f + go * sin(dir) + wy[f]), 1, 4, f + 1 };
            }
            step(&s, t, 3, ASKED);
        }
        lift(&s, 0.2);
        double way = fabs(cos(dir)) > fabs(sin(dir)) ? cos(dir) : sin(dir);
        good += fabs(s.turned * (way > 0 ? 1 : -1) / (length / 4.5) - 1) < 0.15;
    }
    CHECK(good >= N * 0.98, "only %d of %d", good, N);
}

static void can_leave_turns_out(void) {
    Sim s = sim(0.05, 0);
    Tremor w = { 0 };
    learned(&s, 23);
    s.k.only_asked = true;
    for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 45, 180 * at, NOTHING);
    CHECK(s.began == 0, "a turn was not left out");
    lift(&s, 0.3);
    for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 45, 180 * at, ASKED);
    CHECK(s.held && s.began == 1, "did not follow when asked");
    lift(&s, 0.3);
    turn_cap(&s, 23, 0, 90, 120, false);
    CHECK(s.held && s.cap == 0, "the cap was left out too");
}

static void drop_waits_for_the_fingers_to_lift(void) {
    Sim s = sim(0, 0);
    Tremor w = { 0 };
    for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 45, 180 * at, NOTHING);
    CHECK(s.held, "not picked up");
    knob_drop(&s.k);
    for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 45, 90 + 180 * at, ASKED);
    CHECK(!s.held && s.began == 1, "picked up again without lifting");
    lift(&s, 0.1);
    for (double at = 0; at < 0.5; at += DT) fingers(&s, &w, 65, 40, 45, 180 * at, NOTHING);
    CHECK(s.held && s.began == 2, "did not come back after lifting");
}

static void survives_nonsense(void) {
    for (int round = 0; round < 300; round++) {
        Sim s = sim(0, 0);
        if (round % 3 == 0) learned(&s, 23);
        for (int i = 0; i < 400; i++) {
            KnobTouch t[16];
            int n = rand() % 17;
            for (int j = 0; j < n; j++)
                t[j] = (KnobTouch){ (float)between(-30, 160), (float)between(-30, 110), (float)between(0, 3), rand() % 8, rand() % 6 };
            KnobHint hint = { rand() % 2, rand() % 5 == 0, rand() % 2 };
            step(&s, t, n, hint);
            s.t += rand() % 40 == 0 ? between(-0.5, 2) : 0;  // clocks can jump
        }
        lift(&s, 3);
        CHECK(!s.held && isfinite(s.turned), "held %d, turned %f", s.held, s.turned);
        CHECK(s.began == s.ended, "began %d ended %d", s.began, s.ended);
    }
}

// ---- Learning and checking a cap ----

static void learns_a_cap(void) {
    Knob k;
    knob_init(&k);
    double spacings[] = { 23, 23.8, 29 };
    KnobLearnResult want[] = { KNOB_LEARNED, KNOB_TOO_SIMILAR, KNOB_LEARNED };
    for (int round = 0; round < 3; round++) {
        KnobLearn l;
        knob_learn_init(&l);
        KnobLearnResult r = KNOB_LEARNING;
        KnobCap cap = { 0, 0 };
        for (int i = 0; i < 400 && r == KNOB_LEARNING; i++) {
            KnobTouch t[2] = { { (float)(50 + gauss() * 0.05), 40, 0.5f, 4, 1 },
                               { (float)(50 + spacings[round] + gauss() * 0.05), 40, 0.5f, 4, 2 } };
            r = knob_learn_feed(&l, &k, i * DT, t, 2, &cap);
        }
        CHECK(r == want[round], "round %d gave %d", round, r);
        CHECK(fabs(cap.spacing - spacings[round]) < 0.1, "spacing %.2f", cap.spacing);
        if (r == KNOB_LEARNED) k.caps[k.ncaps++] = cap;
    }
    KnobLearn l;
    knob_learn_init(&l);
    KnobCap cap;
    for (int i = 0; i < 600; i++) {
        KnobTouch t[2] = { { 50, 40, 1, 4, 1 }, { 70 + i * 0.05f, 40, 1, 4, 2 } };
        CHECK(knob_learn_feed(&l, &k, i * DT, t, 2, &cap) == KNOB_LEARNING, "learned a moving pair");
    }
}

static void check_measures_turn(void) {
    KnobCheck c;
    knob_check_init(&c);
    for (int i = 0; i <= 120; i++) {
        double a = -i * M_PI / 120;
        KnobTouch t[2] = { { (float)(60 + 11 * cos(a)), (float)(40 + 11 * sin(a)), 1, 4, 1 },
                           { (float)(60 - 11 * cos(a)), (float)(40 - 11 * sin(a)), 1, 4, 2 } };
        knob_check_feed(&c, t, i % 10 == 9 ? 1 : 2);
    }
    CHECK(fabsf(c.turned - 180) < 1, "%.1f degrees", c.turned);
    CHECK(c.seen == 109 && c.frames == 121, "%d of %d", c.seen, c.frames);
}

int main(int argc, char *argv[]) {
    srand(argc > 1 ? (unsigned)atoi(argv[1]) : 21);
    cap_counts_clicks();
    cap_comes_back_to_where_it_started();
    cap_does_not_chatter_at_rest();
    cap_survives_flickering_feet();
    unlearned_cap_turns_too();
    picks_up_a_learned_cap_when_dropped();
    lets_go_of_a_cap_left_lying();
    tells_caps_apart();
    cap_ignores_a_resting_knuckle();
    follows_turning_fingers();
    can_be_turned_again_and_again();
    follows_swipes_when_asked();
    follows_circles_and_turns_when_asked();
    waits_for_movement_when_asked();
    one_finger_is_never_enough();
    leaves_everyday_gestures_alone();
    lets_go_when_it_was_a_swipe_after_all();
    lets_go_when_one_finger_lifts();
    swipes_past_a_palm_when_asked();
    tells_pressing_from_dragging();
    can_leave_turns_out();
    drop_waits_for_the_fingers_to_lift();
    survives_nonsense();
    learns_a_cap();
    check_measures_turn();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
