// A pretend Mac, so the whole app can run on Linux with GNUstep.
// It plays a short script on a simulated trackpad and prints what the app does.

#import <AppKit/AppKit.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "../src/platform.h"

@implementation NSApplication (Sim)
- (void)setActivationPolicy:(NSInteger)policy { (void)policy; }
@end
@implementation NSMenu (Sim)
- (void)removeAllItems { while ([self numberOfItems]) [self removeItemAtIndex:0]; }
@end
@implementation NSStatusItem (Sim)
- (NSStatusItem *)button { return self; }
@end

static FrameHandler handler;
static float volume = 0.40f, brightness = 0.50f;
static bool muted;
static int ticks, keys;

double pf_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static double jitter(double mm) { return mm * (rand() / (double)RAND_MAX - 0.5) * 2; }
static bool option, button;

// Two contacts round (x, y).
static int two(KnobTouch *t, double x, double y, double gap, double degrees) {
    for (int f = 0; f < 2; f++) {
        double a = -degrees * M_PI / 180 + f * M_PI;
        t[f] = (KnobTouch){ x + cos(a) * gap / 2 + jitter(0.06), y + sin(a) * gap / 2 + jitter(0.06), 0.5f, 4, f + 1 };
    }
    return 2;
}
static int feet(KnobTouch *t, double spacing, double degrees) { return two(t, 60, 40, spacing, degrees); }
static double part(double s, double from, double to) { return fmin(1, fmax(0, (s - from) / (to - from))); }

@interface NSObject (Sim)
- (void)learnCap:(id)sender;
- (void)saveMoments:(id)sender;
- (void)showSettings:(id)sender;
- (void)resetSettings:(id)sender;
@end

// Says when the dial comes and goes, and whether it stands in the way of clicks and scrolls.
static void watch(double s) {
    static int before;
    int now = 0;
    for (NSWindow *w in [NSApp windows])
        if ([w isKindOfClass:[NSPanel class]] && [w isVisible]) now = [w ignoresMouseEvents] ? 1 : 2;
    if (now == before) return;
    before = now;
    printf("%.2fs  dial %s\n", s, now == 0 ? "gone" : now == 1 ? "shown, clicks go through it" : "shown, takes clicks");
    fflush(stdout);
}

@interface Player : NSObject
@end
@implementation Player
- (void)frame:(NSTimer *)timer {
    (void)timer;
    static double start;
    static bool asked;
    if (!start) start = pf_now();
    double s = pf_now() - start;
    int script = getenv("SIM") ? atoi(getenv("SIM")) : 0;
    KnobTouch t[4];
    int n = 0;
    option = button = false;
    switch (script) {
    case 1:  // thumb and finger twist half a turn, spreading as they go
        if (s > 1 && s < 3.2) n = feet(t, 48 + 8 * part(s, 1.2, 2.6), 100 * part(s, 1.2, 2.6));
        break;
    case 2:  // drop the learned 29 mm cap, turn it back a third
        if (s > 2 && s < 5) n = feet(t, 29, -120 * part(s, 2.5, 3.8));
        break;
    case 3:  // hold still
        if (s > 1) n = feet(t, 26, 0);
        break;
    case 4:  // hold through steps 1 and 2 of the check, then turn
        n = feet(t, 23, fmax(0, s - 8.8) * 20);
        break;
    case 5:  // a trackpad that only sees one foot
        feet(t, 23, 0);
        n = 1;
        break;
    case 6:  // choose "Learn a cap", hold one, lift, use it
        if (s > 1 && !asked) { asked = true; [(id)[NSApp delegate] learnCap:nil]; }
        if (s > 1.5 && s < 4) n = feet(t, 26, 30);
        if (s > 5 && s < 7) n = feet(t, 26, 30 + 60 * part(s, 5.5, 6.2));
        break;
    case 7:  // hold Option: swipe right, lift, swipe down
        option = s > 0.8;
        if (s > 1 && s < 1.9) n = two(t, 40 + 45 * part(s, 1.2, 1.7), 40, 22, 5);
        if (s > 2.3 && s < 3.2) n = two(t, 65, 65 - 30 * part(s, 2.5, 3.0), 22, 5);
        break;
    case 8:  // ordinary scrolling and pointing with a resting thumb: nothing may happen
        if (fmod(s, 1) < 0.5 && s < 5) n = two(t, 65, 20 + 45 * part(fmod(s, 1), 0.05, 0.4), 21, 8);
        if (s > 5 && s < 8) {
            t[0] = (KnobTouch){ 50, 6, 1, 4, 1 };
            t[1] = (KnobTouch){ 50 + 45 * sin((s - 5) * 3), 50 + 12 * cos((s - 5) * 5), 0.6f, 4, 2 };
            n = s < 5.8 ? 1 : 2;
        }
        break;
    case 9:  // three fingers twist while the palm lies on the trackpad, then save it
        if (s > 1 && s < 2.4) {
            double turn = 70 * part(s, 1.2, 1.9);
            n = feet(t, 52, turn);
            t[n++] = (KnobTouch){ 60 + 18 * sin(turn * M_PI / 180), 40 + 18 * cos(turn * M_PI / 180), 0.5f, 4, 3 };
            t[n++] = (KnobTouch){ 118, 7, 2, 4, 4 };
        }
        if (s > 4 && !asked) { asked = true; [(id)[NSApp delegate] saveMoments:nil]; }
        break;
    case 10:  // looks like a twist at first, but becomes a swipe: the volume has to come back
        if (s > 1 && s < 2.2) n = two(t, 40 + 60 * part(s, 1.4, 1.8), 40, 45, 14 * part(s, 1.05, 1.25));
        break;
    case 12:  // an ordinary scroll that starts while the dial is still there: it must go through
        option = s > 0.8 && s < 1.9;
        if (s > 1 && s < 1.9) n = two(t, 40 + 45 * part(s, 1.2, 1.7), 40, 22, 5);
        if (s > 2.1 && s < 2.8) n = two(t, 65, 20 + 45 * part(s, 2.15, 2.5), 21, 8);
        break;
    case 13:  // open the settings, then swipe
        if (s > 0.5 && !asked) { asked = true; [(id)[NSApp delegate] showSettings:nil]; }
        option = s > 4;
        if (s > 5 && s < 5.9) n = two(t, 40 + 45 * part(s, 5.2, 5.7), 40, 22, 5);
        break;
    case 14:  // back to the defaults
        if (s > 0.5 && !asked) { asked = true; [(id)[NSApp delegate] resetSettings:nil]; [[NSUserDefaults standardUserDefaults] synchronize]; }
        break;
    case 11:  // Option and a two-finger click: not a swipe, so it has to go through
        option = s > 0.8;
        if (s > 1 && s < 1.5) n = two(t, 65, 40, 22, 5);
        button = s > 1.2 && s < 1.3;
        break;
    }
    handler(t, n, pf_now());
    watch(s);
}
@end

const char *pf_trackpad_start(FrameHandler h) {
    handler = h;
    [NSTimer scheduledTimerWithTimeInterval:1 / 120.0 target:[[Player alloc] init]
                                   selector:@selector(frame:) userInfo:nil repeats:YES];
    return NULL;
}

void pf_trackpad_size(float *width, float *height) { *width = 130; *height = 80; }

bool pf_tick(bool strong) {
    static double last;
    double now = pf_now();
    if (now - last < 0.03 && !strong) return false;
    last = now;
    ticks++; printf("tick %d%s  volume %.2f brightness %.2f\n", ticks, strong ? " firm" : "", volume, brightness);
    fflush(stdout);
    return true;
}
Firmness pf_firmness(Firmness wanted) { return wanted; }
bool pf_key_down(Key key) { return option && (int)key == (getenv("HOLD") ? atoi(getenv("HOLD")) : 0); }
float pf_brightness(void) { return brightness; }
void pf_set_brightness(float v) { brightness = v; }
bool pf_button_down(void) { return button; }
void pf_pointer(float *x, float *y) { *x = *y = 0; }
void pf_hold_pointer(bool hold) { printf("pointer %s\n", hold ? "held" : "free"); fflush(stdout); }
float pf_volume(void) { return volume; }
void pf_set_volume(float v) {
    volume = v;
    if (getenv("SHOW")) { printf("volume %.3f\n", v); fflush(stdout); }
}
bool pf_muted(void) { return muted; }
void pf_set_muted(bool m) { muted = m; }
bool pf_may_press_keys(bool ask) { (void)ask; return true; }
void pf_press_key(int code) { keys++; printf("key %d\n", code); fflush(stdout); }
