// Twistoff: a bottle cap on your trackpad becomes a knob.

#import <AppKit/AppKit.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#import "dial.h"
#include "knob.h"
#include "platform.h"

typedef enum { VOLUME, ARROWS, BRIGHTNESS, ACTIONS } Action;
static NSString *const kActionNames[] = { @"Volume", @"Arrow keys (scrub video)", @"Screen brightness" };
static NSString *const kKeyNames[] = { @"⌥", @"⌃", @"⇧", @"⌘", @"fn" };
enum { KEY_SPACE = 49, KEY_LEFT = 123, KEY_RIGHT = 124 };

static const float SPEED = 1 / 16.0f;     // how much of the range one click of the tracker is worth, at normal speed
static const float DIMMEST = 0.03f;       // never turn the screen all the way off
static const CGFloat MESSAGE_SIZE = 240;
static const double FADE = 0.2;

// ---- Settings ----
//
// Every setting is a number with a name, so they can be set from the terminal too:
//   defaults write twistoff speed 1.5

enum { ACTION, KEY, TWIST, SPEED_UP, CLICKS, FIRM, REVERSE, LOOK, RED, GREEN, BLUE, SIZE, PLACE, STAY,
       BOOST, ACCENT, END, SOUND, LOUDEST, RING, BACK, OPACITY, NUMBER, ICON, HELLO, SETTINGS };
enum { AT_POINTER, AT_CENTER, AT_BOTTOM, AT_CORNER, AT_TOP, AT_LEFT_CORNER, NOWHERE };
enum { END_NOTHING, END_ONE, END_TWO };

static const struct { const char *name; float normal, low, high; } kSettings[SETTINGS] = {
    [ACTION] = { "action", VOLUME, 0, ACTIONS - 1 },
    [KEY] = { "key", KEY_OPTION, 0, KEY_NONE },
    [TWIST] = { "twist", 1, 0, 1 },
    [SPEED_UP] = { "speed", 1, 0.25f, 3 },
    [CLICKS] = { "clicks", 2, 0, 5 },      // which of kClicks
    [FIRM] = { "firmClicks", FIRM_MEDIUM, 0, FIRM_NONE },
    [REVERSE] = { "reverse", 0, 0, 1 },
    [LOOK] = { "look", LOOK_CAP, 0, LOOK_DOTS },
    [RED] = { "red", 0.84f, 0, 1 },
    [GREEN] = { "green", 0.19f, 0, 1 },
    [BLUE] = { "blue", 0.14f, 0, 1 },
    [SIZE] = { "size", 240, 120, 400 },
    [PLACE] = { "place", AT_POINTER, 0, NOWHERE },
    [STAY] = { "stay", 0.6f, 0.1f, 3 },
    [BOOST] = { "boost", 0, 0, 2 },        // which of kBoosts
    [ACCENT] = { "accents", 0, 0, 3 },     // which of kAccents
    [END] = { "end", END_ONE, 0, END_TWO },
    [SOUND] = { "sound", 0, 0, 4 },        // which of kSounds
    [LOUDEST] = { "loudest", 1, 0.1f, 1 },
    [RING] = { "ring", RING_AUTO, 0, RING_HEAT },
    [BACK] = { "background", BACK_DARK, 0, BACK_NONE },
    [OPACITY] = { "opacity", 1, 0.3f, 1 },
    [NUMBER] = { "number", 1, 0, 1 },
    [ICON] = { "icon", 0, 0, 4 },          // which of kIcons
    [HELLO] = { "hello", 1, 0, 1 },
};
static const int kClicks[] = { 8, 16, 32, 64, 100, 0 };  // from one end to the other
static const float kBoosts[] = { 0, 1, 2.5f };              // how much further a quick turn goes
static const int kAccents[] = { 0, 2, 4, 10 };              // parts of the range with a stronger click between them
static NSString *const kSounds[] = { nil, @"Tink", @"Pop", @"Bottle", @"Morse" };  // these come with macOS
static NSString *const kIcons[] = { @"◉", @"♪", @"◐", @"✺", @"⌾" };
static float set[SETTINGS];

// A few settings at once, for how it feels.
static const struct { NSString *name; float clicks, firm, accent, end, sound, boost; } kFeels[] = {
    { @"Whisper", 1, FIRM_LIGHT, 0, END_NOTHING, 0, 0 },
    { @"Every percent", 4, FIRM_MEDIUM, 3, END_ONE, 0, 0 },
    { @"Volume keys", 1, FIRM_MEDIUM, 0, END_ONE, 0, 0 },
    { @"Bank vault", 2, FIRM_STRONG, 2, END_TWO, 0, 0 },
    { @"Soda bottle", 0, FIRM_STRONG, 0, END_TWO, 3, 0 },
    { @"DJ", 4, FIRM_LIGHT, 1, END_TWO, 0, 2 },
};
enum { FEELS = sizeof kFeels / sizeof *kFeels };

// The app lives until you quit it, so its few objects do too. Under ARC this is just x.
#if __has_feature(objc_arc)
#define KEEP(x) (x)
#else
#define KEEP(x) [(x) retain]
#endif

static Knob knob;
static KnobLearn learn;
static Action actions[KNOB_MAX_CAPS];
static bool enabled = true, learning, streaming, recording_on;
static bool held;
static int current = -1;       // which learned cap is in use, or -1 for fingers
static int steps;              // net arrow presses since pick-up
static float turned;           // clicks since pick-up, after speed and direction
static float level, level_from;  // volume or brightness while held
static float place;            // where the hand has turned it to; the level follows in clicks
static bool muted, muted_from;
static int notch;              // the last step it clicked at
static bool at_limit;
static float pace;             // clicks a second, smoothed
static float opacity = 1;      // of the dial, until it fades
static double last_frame, leave_at;
static NSPanel *panel;
static DialView *dial;
static NSTimer *timer;
static NSStatusItem *status;
static NSWindow *window;       // the settings
static DialView *preview;

@interface App : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end
static App *app;

// ---- The dial on screen ----

static Action current_action(void) { return current >= 0 ? actions[current] : (Action)set[ACTION]; }

static void dress(DialView *d, int cap) {
    static const float caps[KNOB_MAX_CAPS][3] = {
        { 0.84f, 0.19f, 0.14f }, { 0.10f, 0.36f, 0.80f }, { 0.05f, 0.50f, 0.34f }, { 0.30f, 0.28f, 0.33f },
    };
    const float *c = cap < 0 ? &set[RED] : caps[cap % KNOB_MAX_CAPS];
    d.look = (Look)set[LOOK];
    d.red = c[0];
    d.green = c[1];
    d.blue = c[2];
    d.ring = (Ring)set[RING];
    d.back = (Back)set[BACK];
}

static void update_dial(void) {
    Action action = current_action();
    dial.value = -1;
    dial.degrees = turned * 360 / KNOB_CLICKS_PER_TURN;
    if (action == ARROWS) {
        dial.big = [NSString stringWithFormat:steps > 0 ? @"+%d" : @"%d", steps];
        dial.label = pf_may_press_keys(false) ? @"arrow keys" : @"needs Accessibility";
    } else if (level < 0) {
        dial.big = @"–";
        dial.label = action == VOLUME ? @"no volume control" : @"no brightness control";
    } else {
        dial.big = muted ? @"mute" : [NSString stringWithFormat:@"%.0f", level * 100];
        dial.label = action == VOLUME ? @"volume" : @"brightness";
        if (!set[NUMBER]) { dial.big = muted ? @"mute" : @""; dial.label = @""; }
        dial.value = muted ? 0 : level;
        dial.degrees = (level - 0.5f) * 270;  // the mark points at the end of the ring
    }
    [dial setNeedsDisplay:YES];
}

// The dial sits right under the pointer, so scrolls and clicks have to go
// through it. Only while a knob is surely in use does it take the ones that
// macOS makes of the same fingers, to keep the page behind still.
static void take_events(bool take) {
    static bool taking;
    if (take != taking) [panel setIgnoresMouseEvents:!take];
    taking = take;
}

static void hold_pointer(bool hold) {
    static bool holding;
    if (hold != holding) pf_hold_pointer(hold);
    holding = hold;
}

static void run_timer(void) {
    if (timer) return;
    timer = KEEP([NSTimer scheduledTimerWithTimeInterval:1 / 60.0 target:app selector:@selector(everyFrame)
                                                userInfo:nil repeats:YES]);
    [[NSRunLoop currentRunLoop] addTimer:timer forMode:NSEventTrackingRunLoopMode];  // also while the menu is open
}

static NSPoint corner_for(int place, CGFloat size) {
    NSPoint at = [NSEvent mouseLocation];
    NSRect f = NSMakeRect(at.x - size, at.y - size, 2 * size, 2 * size);
    for (NSScreen *screen in [NSScreen screens]) if (NSPointInRect(at, [screen frame])) f = [screen frame];
    CGFloat edge = 60, x = at.x - size / 2, y = at.y - size / 2;
    if (place == AT_CENTER || place == AT_BOTTOM) x = NSMidX(f) - size / 2;
    if (place == AT_CENTER) y = NSMidY(f) - size / 2;
    if (place == AT_BOTTOM) y = NSMinY(f) + 2 * edge;
    if (place == AT_TOP) { x = NSMidX(f) - size / 2; y = NSMaxY(f) - size - edge; }
    if (place == AT_LEFT_CORNER) { x = NSMinX(f) + edge; y = NSMaxY(f) - size - edge; }
    if (place == AT_CORNER) { x = NSMaxX(f) - size - edge; y = NSMaxY(f) - size - edge; }
    return NSMakePoint(fmin(fmax(x, NSMinX(f)), NSMaxX(f) - size), fmin(fmax(y, NSMinY(f)), NSMaxY(f) - size));
}

static void show_dial(int place, CGFloat size, float alpha) {
    if (!panel) {
        NSRect frame = NSMakeRect(0, 0, size, size);
        panel = [[NSPanel alloc] initWithContentRect:frame
                                           styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                             backing:NSBackingStoreBuffered defer:NO];
        [panel setOpaque:NO];
        [panel setBackgroundColor:[NSColor clearColor]];
        [panel setHasShadow:NO];
        [panel setLevel:NSScreenSaverWindowLevel];
        [panel setHidesOnDeactivate:NO];
        [panel setReleasedWhenClosed:NO];
        [panel setCollectionBehavior:NSWindowCollectionBehaviorCanJoinAllSpaces |
                                     NSWindowCollectionBehaviorFullScreenAuxiliary |
                                     NSWindowCollectionBehaviorStationary];
        [panel setIgnoresMouseEvents:YES];
        dial = [[DialView alloc] initWithFrame:frame];
        [panel setContentView:dial];
    }
    NSPoint corner = corner_for(place, size);
    NSRect was = [panel frame];
    // Turning again soon after should not make it hop about with the pointer.
    bool near = place == AT_POINTER && hypot(was.origin.x - corner.x, was.origin.y - corner.y) < size / 4;
    if (![panel isVisible] || was.size.width != size || !near)
        [panel setFrame:NSMakeRect(corner.x, corner.y, size, size) display:YES];
    [panel setAlphaValue:opacity = alpha];
    [panel orderFrontRegardless];
    run_timer();
}

static void leave_after(double seconds) { leave_at = pf_now() + seconds; }

static void show_message(NSString *big, NSString *label, double seconds) {
    show_dial(AT_POINTER, MESSAGE_SIZE, 1);
    take_events(false);
    dress(dial, -1);
    dial.big = big;
    dial.label = label;
    dial.value = -1;
    dial.degrees = 0;
    [dial setNeedsDisplay:YES];
    leave_after(seconds);
}

// ---- What the knob does ----

static float read_level(void) { return current_action() == VOLUME ? pf_volume() : pf_brightness(); }

static void write_level(float value) {
    level = value;
    if (current_action() == VOLUME) pf_set_volume(value);
    else pf_set_brightness(value);
}

static void play_sound(void) {
    static NSSound *sound;
    static int loaded;
    int i = (int)set[SOUND];
    if (i != loaded) sound = i ? KEEP([NSSound soundNamed:kSounds[i]]) : nil;
    loaded = i;
    [sound stop];  // or a quick turn would only be heard once
    [sound play];
}

static bool click(bool strong) {
    if (!kClicks[(int)set[CLICKS]]) return true;
    if (!pf_tick(strong)) return false;
    play_sound();
    return true;
}

static void click_at_end(void) {
    if (set[END] == END_NOTHING) return;
    click(true);
    if (set[END] == END_TWO) [app performSelector:@selector(clickAgain) withObject:nil afterDelay:0.09];
}

// Does going from one level to another reach or pass a mark, such as every 10%?
static bool passes_mark(float from, float to) {
    float marks = kAccents[(int)set[ACCENT]], e = 0.001f;
    if (to > from) return floorf(to * marks + e) > floorf(from * marks + e);
    return ceilf(to * marks - e) < ceilf(from * marks - e);
}

// The level only moves together with a click, so every change can be felt. If
// the hand is too quick for the motor, the next click brings a larger step.
static void turn_level(float move) {
    if (level < 0) return;
    float low = current_action() == BRIGHTNESS ? fminf(DIMMEST, level_from) : 0;
    float high = current_action() == VOLUME ? fmaxf(set[LOUDEST], level_from) : 1;  // if it was louder already, let it be
    float want = place + move * SPEED;
    place = fminf(high, fmaxf(low, want));
    bool end = place != want;
    int clicks = kClicks[(int)set[CLICKS]];
    float next = level;
    if (end || !clicks) next = place;
    else if (fabsf(place * clicks - notch) > 0.6f) next = fminf(high, fmaxf(low, roundf(place * clicks) / clicks));
    bool unmute = muted && (next > level || (end && move > 0));

    if (next != level || unmute || (end && !at_limit)) {  // a firm click at the end, then nothing
        if (end && !at_limit && set[END] != END_NOTHING) click_at_end();
        else if ((next != level || unmute) && !click(passes_mark(level, next))) return;  // too soon; the next frame tries again
        if (unmute) pf_set_muted(muted = false);
        if (next != level) write_level(next);
        notch = (int)roundf(place * clicks);
        update_dial();
    }
    at_limit = end || (at_limit && (place < low + 0.02f || place > high - 0.02f));  // a tremble is not a new arrival
}

static void press_arrows(void) {
    while (fabsf(turned - steps) > 0.6f) {
        bool right = turned > steps;
        steps += right ? 1 : -1;
        if (pf_may_press_keys(false)) pf_press_key(right ? KEY_RIGHT : KEY_LEFT);
        click(false);
    }
}

// A cap can be pressed. Fingers press by accident while they turn, so they do nothing.
static void pressed(void) {
    if (!held || current < 0) return;
    if (current_action() == VOLUME) pf_set_muted(muted = !muted);
    else if (current_action() == ARROWS && pf_may_press_keys(false)) pf_press_key(KEY_SPACE);
    update_dial();
}

// It was a swipe after all, so leave things as they were.
static void put_back(void) {
    if (current_action() == ARROWS || level < 0) return;
    if (level != level_from) write_level(level_from);
    if (muted != muted_from) pf_set_muted(muted_from);
    place = level_from;
    muted = muted_from;
    turned = 0;
    update_dial();
}

static void print_turns(KnobOut o) {
    if (o.began) printf("hold %d\n", o.cap + 1);
    for (int i = 0; i < abs(o.clicks); i++) {
        printf("turn %+d\n", o.clicks > 0 ? 1 : -1);
        pf_tick(false);
    }
    if (o.ended) printf("release\n");
    if (o.began || o.clicks || o.ended) fflush(stdout);
}

// A quick turn goes further, if that is wanted.
static float boosted(float move) {
    static double before;
    double now = pf_now(), dt = fmin(0.05, fmax(0.004, now - before));
    before = now;
    pace += (fabsf(move) / (float)dt - pace) * 0.2f;
    return move * (1 + kBoosts[(int)set[BOOST]] * fminf(1, pace / 12));
}

static void use(KnobOut o) {
    held = o.held;
    if (o.began) {
        current = o.cap;
        run_timer();
    }
    if (streaming) { print_turns(o); return; }
    if (o.began) {
        steps = 0;
        turned = 0;
        at_limit = false;
        pace = 0;
        level = level_from = place = read_level();
        muted = muted_from = current_action() == VOLUME && pf_muted();
        notch = (int)roundf(level * kClicks[(int)set[CLICKS]]);
        if (set[PLACE] != NOWHERE) show_dial((int)set[PLACE], set[SIZE], set[OPACITY]);
        else [panel orderOut:nil];
        dial.pressed = pressed;
        dress(dial, current);
    }
    if (o.held && o.sure) {
        take_events(true);
        hold_pointer(true);
    }
    float move = boosted(o.move) * set[SPEED_UP] * (set[REVERSE] ? -1 : 1);
    turned += move;
    if (current_action() == ARROWS) press_arrows();
    else if (o.held || move != 0) turn_level(move);
    if (o.began || o.move != 0) update_dial();
    if (o.mistake) put_back();
    if (o.ended) {
        hold_pointer(false);
        leave_after(o.mistake || o.turned == 0 ? 0 : set[STAY]);
    }
}

// ---- Learned caps ----

static void save_caps(void) {
    NSMutableArray *list = [NSMutableArray array];
    for (int i = 0; i < knob.ncaps; i++)
        [list addObject:@{ @"spacing" : @(knob.caps[i].spacing), @"size" : @(knob.caps[i].size),
                           @"action" : @((int)actions[i]) }];
    [[NSUserDefaults standardUserDefaults] setObject:list forKey:@"caps"];
    [[NSUserDefaults standardUserDefaults] synchronize];
}

// Puts the settings that others keep a copy of where they belong.
static void apply_settings(void) {
    knob.only_asked = !set[TWIST];
    set[FIRM] = pf_firmness((Firmness)set[FIRM]);
    [[status button] setTitle:kIcons[(int)set[ICON]]];
}

static void change(int i, float value) {
    set[i] = fminf(kSettings[i].high, fmaxf(kSettings[i].low, value));
    apply_settings();
    [[NSUserDefaults standardUserDefaults] setObject:@(set[i])
                                              forKey:[NSString stringWithUTF8String:kSettings[i].name]];
    [[NSUserDefaults standardUserDefaults] synchronize];  // Ctrl-C may come next
}

static void load_settings(void) {
    NSUserDefaults *saved = [NSUserDefaults standardUserDefaults];
    for (int i = 0; i < SETTINGS; i++) {
        id value = [saved objectForKey:[NSString stringWithUTF8String:kSettings[i].name]];
        set[i] = kSettings[i].normal;
        if (![value respondsToSelector:@selector(floatValue)]) continue;
        float v = [value floatValue];
        if (v >= kSettings[i].low && v <= kSettings[i].high) set[i] = v;
    }
    for (NSDictionary *d in [saved arrayForKey:@"caps"]) {
        if (knob.ncaps == KNOB_MAX_CAPS) break;
        int action = [[d objectForKey:@"action"] intValue];
        actions[knob.ncaps] = action > 0 && action < ACTIONS ? (Action)action : VOLUME;
        knob.caps[knob.ncaps++] = (KnobCap){ [[d objectForKey:@"spacing"] floatValue],
                                             [[d objectForKey:@"size"] floatValue] };
    }
}

static void learn_from(const KnobTouch *t, int n, double now) {
    KnobCap cap;
    KnobLearnResult result = knob_learn_feed(&learn, &knob, now, t, n, &cap);
    if (result == KNOB_LEARNING) {
        dial.value = learn.progress;
        [dial setNeedsDisplay:YES];
        return;
    }
    learning = false;
    pf_tick(true);
    knob_drop(&knob);  // the cap is still there; it has to lift before it does anything
    if (result == KNOB_TOO_SIMILAR) {
        show_message(@"Too alike", @"move its feet 3 mm", 2.5);
        return;
    }
    int i = knob.ncaps++;
    knob.caps[i] = cap;
    actions[i] = i == 1 ? ARROWS : VOLUME;
    save_caps();
    show_message([NSString stringWithFormat:@"Cap %d", i + 1],
                 [NSString stringWithFormat:@"learned, %.1f mm", cap.spacing], 2);
    if (actions[i] == ARROWS) pf_may_press_keys(true);
}

// ---- Recording ----

// The last half minute of contacts, in memory only, so that a missed gesture
// can be saved after it happened. See "It missed that" in the menu.
typedef struct {
    double t;
    int n;
    KnobTouch touch[6];
    KnobHint hint;
    char what;  // b: picked up, h: held, e: let go, -: nothing
} Moment;

enum { MOMENTS = 3600 };
static Moment moments[MOMENTS];
static int moment;
static FILE *recording;

static void write_header(FILE *f) {
    float width, height;
    pf_trackpad_size(&width, &height);
    fprintf(f, "# trackpad %.1f x %.1f mm\n", width, height);
    for (int i = 0; i < knob.ncaps; i++) fprintf(f, "# cap %.2f %.3f\n", knob.caps[i].spacing, knob.caps[i].size);
    fprintf(f, "phase,time,contacts,x_mm,y_mm,size,state,id,option,button,pointing,knob\n");
}

static void write_moment(FILE *f, int phase, const Moment *m) {
    static int before;
    if (m->n == 0 && before != 0) fprintf(f, "%d,%.4f,0,,,,,,,,,%c\n", phase, m->t, m->what);
    for (int i = 0; i < m->n; i++)
        fprintf(f, "%d,%.4f,%d,%.2f,%.2f,%.3f,%d,%d,%d,%d,%d,%c\n", phase, m->t, m->n, m->touch[i].x, m->touch[i].y,
                m->touch[i].size, m->touch[i].state, m->touch[i].id, m->hint.asked, m->hint.pressed, m->hint.pointing, m->what);
    before = m->n;
}

static void start_recording(const char *file) {
    recording = fopen(file, "w");
    if (!recording) return;
    setvbuf(recording, NULL, _IOLBF, 0);  // so Ctrl-C loses nothing
    write_header(recording);
}

static void record(int phase, const KnobTouch *t, int n, double time, KnobHint hint, char what) {
    Moment *m = &moments[moment++ % MOMENTS];
    m->t = time;
    m->n = MIN(n, 6);
    memcpy(m->touch, t, sizeof *t * m->n);
    m->hint = hint;
    m->what = what;
    if (recording) write_moment(recording, phase, m);
}

// ---- Frames ----

static int touching(const KnobTouch *t, int n, KnobTouch *out) {
    int kept = 0;
    for (int i = 0; i < n; i++)
        if (t[i].state == 3 || t[i].state == 4) out[kept++] = t[i];  // landing or resting
    return kept;
}

// What macOS knows about the same fingers.
static KnobHint hint_now(int n, double t) {
    static float was_x, was_y;
    static double moved = -1;
    KnobHint hint = { false, false, false };
    if (n == 0) return hint;
    float x, y;
    pf_pointer(&x, &y);
    if (hypotf(x - was_x, y - was_y) > 1.5f) moved = t;
    was_x = x;
    was_y = y;
    hint.asked = pf_key_down((Key)set[KEY]);
    hint.pressed = pf_button_down();
    hint.pointing = t - moved < 0.12;
    return hint;
}

static void on_frame(const KnobTouch *all, int n, double t) {
    KnobTouch down[MAX_TOUCHES];
    int touches = touching(all, n, down);
    KnobHint hint = hint_now(touches, t);
    char what = '-';
    last_frame = t;
    if (learning) {
        learn_from(down, touches, t);
    } else if (enabled) {
        KnobOut o = knob_feed(&knob, t, down, touches, hint);
        what = o.began ? 'b' : o.ended ? 'e' : o.held ? 'h' : '-';
        use(o);
    }
    // A finger that lands after a swipe is starting something new. The dial may
    // still be there, but from here on it must not be in the way.
    if (!held && touches > 0) take_events(false);
    record(0, all, n, t, hint, what);
}

// ---- The settings window ----

enum { WIDTH = 900, HEIGHT = 700, ROW = 34, LEFT = 170, COLUMN = 450 };
static CGFloat row_y, column;
static NSTextField *readouts[SETTINGS];
static NSView *controls[SETTINGS];

static NSTextField *add_text(NSString *text, CGFloat x, CGFloat width, bool bold, bool right) {
    NSTextField *t = [[NSTextField alloc] initWithFrame:NSMakeRect(column + x, row_y + 2, width, 18)];
    [t setStringValue:text];
    [t setEditable:NO];
    [t setBezeled:NO];
    [t setDrawsBackground:NO];
    [t setFont:bold ? [NSFont boldSystemFontOfSize:13] : [NSFont systemFontOfSize:13]];
    if (right) [t setAlignment:NSTextAlignmentRight];
    [[window contentView] addSubview:t];
    return t;
}

static void add_heading(NSString *text) {
    row_y -= 8;
    add_text(text, 24, 200, true, false);
    row_y -= ROW - 4;
}

// Every control carries the number of its setting.
static void add_control(int i, NSString *label, NSControl *c) {
    if (label) add_text(label, 24, LEFT - 36, false, true);
    [c setTag:i];
    [c setTarget:app];
    [c setAction:@selector(settingChanged:)];
    [[window contentView] addSubview:c];
    controls[i] = c;
    row_y -= ROW;
}

static void add_choice(int i, NSString *label, NSArray *names) {
    NSPopUpButton *b = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(column + LEFT - 3, row_y - 3, 230, 26) pullsDown:NO];
    for (NSString *name in names) [b addItemWithTitle:name];
    add_control(i, label, b);
}

static void add_slider(int i, NSString *label) {
    NSSlider *s = [[NSSlider alloc] initWithFrame:NSMakeRect(column + LEFT, row_y, 160, 22)];
    [s setMinValue:kSettings[i].low];
    [s setMaxValue:kSettings[i].high];
    [s setContinuous:YES];
    readouts[i] = add_text(@"", LEFT + 168, 60, false, false);
    add_control(i, label, s);
}

static void add_switch(int i, NSString *title) {
    NSButton *b = [[NSButton alloc] initWithFrame:NSMakeRect(column + LEFT - 2, row_y, 260, 22)];
    [b setButtonType:NSButtonTypeSwitch];
    [b setTitle:title];
    add_control(i, nil, b);
}

// Makes the window and the preview show what is set.
static void refresh_settings(void) {
    if (!window) return;
    for (int i = 0; i < SETTINGS; i++) {
        NSView *c = controls[i];
        if ([c isKindOfClass:[NSPopUpButton class]]) [(NSPopUpButton *)c selectItemAtIndex:(NSInteger)set[i]];
        else if ([c isKindOfClass:[NSSlider class]]) [(NSSlider *)c setDoubleValue:set[i]];
        else if ([c isKindOfClass:[NSColorWell class]])
            [(NSColorWell *)c setColor:[NSColor colorWithCalibratedRed:set[RED] green:set[GREEN] blue:set[BLUE] alpha:1]];
        else if ([c isKindOfClass:[NSButton class]]) [(NSButton *)c setState:set[i] != 0];
    }
    [readouts[SPEED_UP] setStringValue:[NSString stringWithFormat:@"%.2f×", set[SPEED_UP]]];
    [readouts[SIZE] setStringValue:[NSString stringWithFormat:@"%.0f pt", set[SIZE]]];
    [readouts[STAY] setStringValue:[NSString stringWithFormat:@"%.1f s", set[STAY]]];
    [readouts[LOUDEST] setStringValue:[NSString stringWithFormat:@"%.0f%%", set[LOUDEST] * 100]];
    [readouts[OPACITY] setStringValue:[NSString stringWithFormat:@"%.0f%%", set[OPACITY] * 100]];

    CGFloat size = set[SIZE] / 2;  // half size
    [preview setFrame:NSMakeRect(COLUMN + 225 - size / 2, HEIGHT - 120 - size / 2, size, size)];
    dress(preview, -1);
    bool arrows = set[ACTION] == ARROWS;
    preview.big = arrows ? @"+3" : @"60";
    preview.label = arrows ? @"arrow keys" : set[ACTION] == BRIGHTNESS ? @"brightness" : @"volume";
    if (!arrows && !set[NUMBER]) preview.big = preview.label = @"";
    [preview setAlphaValue:set[OPACITY]];
    preview.value = arrows ? -1 : 0.6f;
    preview.degrees = arrows ? 51 : 27;
    [preview setHidden:set[PLACE] == NOWHERE];
    [[window contentView] setNeedsDisplay:YES];
}

static void make_settings_window(void) {
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, WIDTH, HEIGHT)
                                         styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                           backing:NSBackingStoreBuffered defer:NO];
    [window setTitle:@"Twistoff Settings"];
    [window setReleasedWhenClosed:NO];
    column = 0;
    row_y = HEIGHT - 40;
    add_heading(@"What it does");
    add_choice(ACTION, @"Fingers control", @[ kActionNames[0], kActionNames[1], kActionNames[2] ]);
    add_choice(KEY, @"Hold and swipe", @[ @"⌥ Option", @"⌃ Control", @"⇧ Shift", @"⌘ Command", @"fn", @"Off" ]);
    add_switch(TWIST, @"Twist two fingers with no key held");
    add_heading(@"How it feels");
    add_slider(SPEED_UP, @"Speed");
    add_choice(BOOST, @"Quick turns", @[ @"Go no further", @"Go a little further", @"Go much further" ]);
    add_choice(CLICKS, @"Clicks", @[ @"8 from end to end", @"16 from end to end", @"32 from end to end",
                                     @"64 from end to end", @"100, one for every 1%", @"None" ]);
    add_choice(FIRM, @"Click strength", @[ @"Gentle (Apple's own)", @"Firm 1: light", @"Firm 2: medium",
                                           @"Firm 3: strong", @"No vibration" ]);
    add_choice(ACCENT, @"Stronger click", @[ @"Nowhere", @"Halfway", @"At every quarter", @"At every 10%" ]);
    add_choice(END, @"At either end", @[ @"Nothing", @"One strong click", @"Two strong clicks" ]);
    add_choice(SOUND, @"Click sound", @[ @"None", @"Tink", @"Pop", @"Bottle", @"Morse" ]);
    add_slider(LOUDEST, @"Loudest volume");
    add_switch(REVERSE, @"Turn the other way round");
    add_heading(@"The app");
    add_choice(ICON, @"Menu bar icon", @[ kIcons[0], kIcons[1], kIcons[2], kIcons[3], kIcons[4] ]);
    add_switch(HELLO, @"Show a hint when it starts");

    column = COLUMN;
    row_y = HEIGHT - 240;
    add_heading(@"The dial");
    add_choice(LOOK, @"Look", @[ @"Bottle cap", @"Smooth knob", @"Ring only", @"Vinyl record", @"Dots" ]);
    add_control(RED, @"Colour", [[NSColorWell alloc] initWithFrame:NSMakeRect(column + LEFT, row_y - 2, 48, 24)]);
    add_choice(RING, @"Ring colour", @[ @"Automatic", @"Black or white", @"Same as the dial", @"Green to red" ]);
    add_choice(BACK, @"Background", @[ @"Dark", @"Light", @"None" ]);
    add_slider(SIZE, @"Size");
    add_slider(OPACITY, @"Opacity");
    add_choice(PLACE, @"Appears", @[ @"At the pointer", @"Middle of the screen", @"Bottom of the screen",
                                     @"Top right corner", @"Top of the screen", @"Top left corner", @"Nowhere" ]);
    add_slider(STAY, @"Stays for");
    add_switch(NUMBER, @"Show the number");

    NSButton *reset = [[NSButton alloc] initWithFrame:NSMakeRect(WIDTH - 184, 20, 160, 28)];
    [reset setTitle:@"Reset to defaults"];
    [reset setBezelStyle:NSBezelStyleRounded];
    [reset setTarget:app];
    [reset setAction:@selector(resetSettings:)];
    [[window contentView] addSubview:reset];
    preview = [[DialView alloc] initWithFrame:NSMakeRect(COLUMN + 125, HEIGHT - 220, 200, 200)];
    [[window contentView] addSubview:preview];
    [window center];
}

@implementation App

- (void)showSettings:(id)sender {
    (void)sender;
    if (!window) make_settings_window();
    refresh_settings();
    [NSApp activateIgnoringOtherApps:YES];
    [window makeKeyAndOrderFront:nil];
}

- (void)settingChanged:(NSControl *)c {
    int i = (int)[c tag];
    [self letGo];
    if ([c isKindOfClass:[NSColorWell class]]) {
        NSColor *color = [[(NSColorWell *)c color] colorUsingColorSpace:[NSColorSpace genericRGBColorSpace]];
        if (!color) return;  // a pattern, not a colour
        change(RED, [color redComponent]);
        change(GREEN, [color greenComponent]);
        change(BLUE, [color blueComponent]);
    } else if ([c isKindOfClass:[NSPopUpButton class]]) {
        change(i, [(NSPopUpButton *)c indexOfSelectedItem]);
    } else if ([c isKindOfClass:[NSSlider class]]) {
        change(i, [c doubleValue]);
    } else {
        change(i, [(NSButton *)c state] != 0);
    }
    if (i == ACTION && set[ACTION] == ARROWS) pf_may_press_keys(true);
    if (i == FIRM || i == CLICKS || i == SOUND) click(false);
    if (i == ACCENT && set[ACCENT]) click(true);
    if (i == END) click_at_end();
    refresh_settings();
}

- (void)clickAgain { click(true); }

- (void)chooseFeel:(NSMenuItem *)item {
    int i = (int)[item tag];
    [self letGo];
    change(CLICKS, kFeels[i].clicks);
    change(FIRM, kFeels[i].firm);
    change(ACCENT, kFeels[i].accent);
    change(END, kFeels[i].end);
    change(SOUND, kFeels[i].sound);
    change(BOOST, kFeels[i].boost);
    click(false);
    refresh_settings();
}

- (void)resetSettings:(id)sender {
    (void)sender;
    [self letGo];
    for (int i = 0; i < SETTINGS; i++) change(i, kSettings[i].normal);
    refresh_settings();
}

- (void)chooseFingers:(NSMenuItem *)item {
    [self letGo];
    change(ACTION, [item tag]);
    if (set[ACTION] == ARROWS) pf_may_press_keys(true);
    refresh_settings();
}

- (void)everyFrame {
    double now = pf_now();
    // Frames can stop the moment the trackpad is empty, so let go here too.
    if (held && now - last_frame > 0.3) use(knob_feed(&knob, now, NULL, 0, (KnobHint){ false, false, false }));
    if (held || now < leave_at) return;
    double left = 1 - (now - leave_at) / FADE;
    if (left > 0) { [panel setAlphaValue:left * opacity]; return; }
    [panel orderOut:nil];
    take_events(false);
    [timer invalidate];
    timer = nil;
}

- (void)letGo {
    knob_drop(&knob);
    if (held) leave_after(0);
    held = false;
    take_events(false);
    hold_pointer(false);
}

- (void)toggle:(id)sender { (void)sender; enabled = !enabled; [self letGo]; }
// Writes the last half minute to a file, for tuning.
- (void)saveMoments:(id)sender {
    (void)sender;
    char name[64];
    time_t now = time(NULL);
    strftime(name, sizeof name, "twistoff-missed-%H%M%S.csv", localtime(&now));
    FILE *f = fopen(name, "w");
    if (f) {
        write_header(f);
        for (int i = moment > MOMENTS ? moment - MOMENTS : 0; i < moment; i++)
            if (moments[i % MOMENTS].t > pf_now() - 30) write_moment(f, 0, &moments[i % MOMENTS]);
        fclose(f);
        printf("Saved %s\n", name);
        fflush(stdout);
    }
    show_message(f ? @"Saved" : @"Not saved", f ? @"thanks" : @"cannot write here", 1.5);
}

- (void)learnCap:(id)sender {
    (void)sender;
    [self letGo];
    knob_learn_init(&learn);
    learning = true;
    show_message(@"Hold", @"a cap still", 1e9);
    dial.pressed = NULL;
    dress(dial, knob.ncaps);
    dial.degrees = 0;
    dial.value = 0;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(giveUpLearning) object:nil];
    [self performSelector:@selector(giveUpLearning) withObject:nil afterDelay:20];
}

- (void)giveUpLearning {
    if (!learning) return;
    learning = false;
    show_message(@"No cap", @"seen. Try make check", 2.5);
}

- (void)chooseAction:(NSMenuItem *)item {
    int cap = (int)[item tag] / 10;
    actions[cap] = (Action)([item tag] % 10);
    if (actions[cap] == ARROWS) pf_may_press_keys(true);
    save_caps();
}

- (void)forget:(NSMenuItem *)item {
    for (int i = (int)[item tag]; i + 1 < knob.ncaps; i++) {
        knob.caps[i] = knob.caps[i + 1];
        actions[i] = actions[i + 1];
    }
    knob.ncaps--;
    save_caps();
}

static NSMenuItem *add(NSMenu *menu, NSString *title, SEL action) {
    NSMenuItem *item = (NSMenuItem *)[menu addItemWithTitle:title action:action keyEquivalent:@""];
    [item setTarget:action == @selector(terminate:) ? (id)NSApp : app];
    return item;
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];
    [menu setAutoenablesItems:NO];
    [add(menu, enabled ? @"On" : @"Off", @selector(toggle:)) setState:enabled];
    [menu addItem:[NSMenuItem separatorItem]];
    for (int a = 0; a < ACTIONS; a++) {
        NSMenuItem *item = add(menu, [@"Fingers: " stringByAppendingString:kActionNames[a]], @selector(chooseFingers:));
        [item setTag:a];
        [item setState:(int)set[ACTION] == a];
    }
    for (int i = 0; i < knob.ncaps; i++) {
        NSMenu *sub = [[NSMenu alloc] initWithTitle:@""];
        [sub setAutoenablesItems:NO];
        for (int a = 0; a < ACTIONS; a++) {
            NSMenuItem *item = add(sub, kActionNames[a], @selector(chooseAction:));
            [item setTag:i * 10 + a];
            [item setState:(int)actions[i] == a];
        }
        [sub addItem:[NSMenuItem separatorItem]];
        [add(sub, @"Forget this cap", @selector(forget:)) setTag:i];
        NSString *title = [NSString stringWithFormat:@"Cap %d (%.1f mm): %@", i + 1, knob.caps[i].spacing,
                                                     kActionNames[actions[i]]];
        [add(menu, title, NULL) setSubmenu:sub];
    }
    [add(menu, @"Learn a cap…", @selector(learnCap:)) setEnabled:knob.ncaps < KNOB_MAX_CAPS];
    [menu addItem:[NSMenuItem separatorItem]];
    NSMenu *feels = [[NSMenu alloc] initWithTitle:@""];
    [feels setAutoenablesItems:NO];
    for (int i = 0; i < FEELS; i++) {
        NSMenuItem *item = add(feels, kFeels[i].name, @selector(chooseFeel:));
        [item setTag:i];
        [item setState:set[CLICKS] == kFeels[i].clicks && set[FIRM] == kFeels[i].firm && set[ACCENT] == kFeels[i].accent
                       && set[END] == kFeels[i].end && set[SOUND] == kFeels[i].sound && set[BOOST] == kFeels[i].boost];
    }
    [add(menu, @"Feel", NULL) setSubmenu:feels];
    add(menu, @"Settings…", @selector(showSettings:));
    add(menu, @"It missed that: save the last 30 seconds", @selector(saveMoments:));
    [menu addItem:[NSMenuItem separatorItem]];
    add(menu, @"Quit Twistoff", @selector(terminate:));
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    const char *problem = pf_trackpad_start(on_frame);
    if (problem) {
        fprintf(stderr, "%s\n", problem);
        exit(1);
    }
    if (recording_on) {
        start_recording("twistoff-log.csv");
        printf("Recording where your fingers touch to twistoff-log.csv, in this folder.\n"
               "Twist a few times the way that goes wrong, then press Ctrl-C.\n");
        fflush(stdout);
    }
    if (streaming) return;
    status = KEEP([[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength]);
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@""];
    [menu setDelegate:self];
    [status setMenu:menu];
    apply_settings();
    if (!set[HELLO]) return;
    if (set[KEY] != KEY_NONE) show_message(kKeyNames[(int)set[KEY]], @"+ two-finger swipe", 3);
    else show_message(@"Ready", set[TWIST] ? @"twist two fingers" : @"twist a cap", 3);
}

- (void)applicationWillTerminate:(NSNotification *)note {
    (void)note;
    hold_pointer(false);
}

@end

// ---- The foil check: twistoff --check ----

static KnobCheck check;
static int check_phase;

static void check_frame(const KnobTouch *all, int n, double t) {
    KnobTouch down[MAX_TOUCHES];
    if (!check_phase) return;
    record(check_phase, all, n, t, (KnobHint){ false, false, false }, '-');
    knob_check_feed(&check, down, touching(all, n, down));
}

static KnobCheck check_step(int phase, const char *instruction, double seconds) {
    printf("\n%d of 3. %s\n   Press Return when you are ready. ", phase, instruction);
    fflush(stdout);
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {}
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];  // drop old frames
    knob_check_init(&check);
    check_phase = phase;
    printf("   Measuring for %.0f seconds...\n", seconds);
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
    check_phase = 0;
    int percent = check.frames ? 100 * check.seen / check.frames : 0;
    printf("   Both feet seen in %d of %d frames (%d%%)", check.seen, check.frames, percent);
    if (check.seen) printf(", %.1f mm apart, varying by %.1f mm", check.sum / check.seen, check.high - check.low);
    printf("\n");
    return check;
}

static int run_check(void) {
    const char *problem = pf_trackpad_start(check_frame);
    if (problem) {
        fprintf(stderr, "%s\n", problem);
        return 1;
    }
    const char *file = "twistoff-check.csv";
    start_recording(file);
    printf("This checks whether your trackpad can see your cap.\n");
    KnobCheck alone = check_step(1, "Put the cap on the trackpad and take your hand away.", 4);
    KnobCheck held = check_step(2, "Hold the cap by its foil grip and keep it still.", 4);
    KnobCheck turned = check_step(3, "Turn it slowly clockwise, about a quarter turn.", 5);

    bool seen = held.seen > 120 && held.seen > held.frames * 0.6;
    bool steady = seen && held.high - held.low < 2;
    bool turns = turned.seen > 120 && turned.turned > 45;
    printf("\n");
    if (seen && steady && turns) {
        printf("IT WORKS. Turned %.0f degrees. Start it with: make run\n", turned.turned);
        if (alone.seen > alone.frames * 0.5 && alone.seen > 120)
            printf("Your trackpad sees this cap even with no hand on it.\n");
    } else if (!seen) {
        printf("NOT YET. The trackpad does not see both feet while you hold the cap.\n"
               "Try these in order:\n"
               "  - make each foot wider, 7 to 8 mm across and flat\n"
               "  - check the foil runs unbroken from the feet up to your fingers\n"
               "  - use only one layer of tape under the feet\n");
    } else if (!steady) {
        printf("NEARLY. Both feet show up but they jump around by %.1f mm.\n"
               "Make the feet flat and the same size, and keep them at least 15 mm apart.\n",
               held.high - held.low);
    } else if (turned.turned < -45) {
        printf("It turned %.0f degrees anticlockwise. If you turned it clockwise, that is a bug.\n", -turned.turned);
    } else {
        printf("NEARLY. The trackpad sees the cap, but only %.0f degrees of turn.\n"
               "Run it again and turn further, pressing evenly.\n", fabsf(turned.turned));
    }
    if (recording) printf("Everything measured is in %s.\n", file);
    return seen && steady && turns ? 0 : 2;
}

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        if (argc > 1 && !strcmp(argv[1], "--check")) return run_check();
        streaming = argc > 1 && !strcmp(argv[1], "--stream");
        recording_on = argc > 1 && !strcmp(argv[1], "--record");
        if (argc > 1 && !streaming && !recording_on) {
            printf("twistoff            run in the menu bar\n"
                   "twistoff --check    test whether the trackpad sees your cap\n"
                   "twistoff --record   run, and save every contact to twistoff-log.csv\n"
                   "twistoff --stream   print hold, turn and release for other programs\n");
            return strcmp(argv[1], "--help") != 0;
        }
        knob_init(&knob);
        load_settings();
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        app = [[App alloc] init];
        [NSApp setDelegate:app];
        [NSApp run];
    }
    return 0;
}
