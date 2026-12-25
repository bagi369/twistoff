// knob: turns raw trackpad contacts into a physical knob.
//
// Plain C, no Apple headers, no allocation. Feed it every trackpad frame; it
// tells you when a knob is being held and how far it has turned.
//
// There are three ways to hold it:
//   - Turn two fingers. That is recognised by itself.
//   - Tell it that the touch is meant for the knob, as the app does while Option
//     is held. Then any movement of two fingers counts, a swipe, a circle or a
//     turn, and nothing has to be guessed.
//   - A bottle cap with two foil feet. The trackpad sees two dots a fixed
//     distance apart, and that distance tells one learned cap from another.

#ifndef KNOB_H
#define KNOB_H

#include <stdbool.h>

#define KNOB_MAX_CAPS 4
#define KNOB_CLICKS_PER_TURN 21  // a crown cap has 21 teeth

typedef struct {
    float x, y;   // millimetres, x to the right, y away from you
    float size;   // contact strength, in the trackpad's own units
    int state;    // the trackpad's own contact state; the tracker does not look at it
    int id;       // stays the same for one finger until it lifts
} KnobTouch;

// What the caller knows about a frame that the contacts do not show.
typedef struct {
    bool asked;     // it is meant for the knob, whatever it looks like
    bool pressed;   // a mouse button is down, so it may be a click or a drag
    bool pointing;  // the pointer is moving, so macOS takes it for pointing
} KnobHint;

typedef struct {
    float spacing;  // millimetres between the two feet
    float size;     // average contact strength of the feet
} KnobCap;

typedef struct {
    bool held;       // a knob is in use
    bool began;      // it was picked up in this frame
    bool ended;      // it was let go in this frame
    bool sure;       // it is meant: a cap, asked for and moving, or turned far enough
    bool mistake;    // with ended: it was never sure, and turned out to be an ordinary swipe
    int cap;         // index of the learned cap, or -1 for fingers or an unknown cap
    float move;      // clicks turned in this frame, in fractions, clockwise positive
    float turned;    // the same since pick-up
    int clicks;      // whole clicks passed in this frame
} KnobOut;

#define HAND_CONTACTS 5
#define HAND_FRAMES 96   // about 0.8 seconds

typedef struct { int id; float x, y; } HandSpot;
typedef struct { double t; int n; HandSpot spot[HAND_CONTACTS]; } HandFrame;

typedef struct {
    KnobCap caps[KNOB_MAX_CAPS];
    int ncaps;
    bool only_asked; // follow fingers only when asked to, and do not look for turns

    // Everything below is private.
    bool wait;       // ignore everything until the trackpad is empty
    double t_last;
    float turned;
    int notch;

    struct {         // following fingers
        HandFrame past[HAND_FRAMES];
        int newest, count, next_id;
        struct { int id, raw; float x, y; double t, since; bool here; } finger[HAND_CONTACTS];
        bool held, asked, moving, sliding;
        int a, b, lead;                  // the two fingers being followed, and the one a swipe goes by
        double t_both, t_moved, t_ended; // when both were last seen, when they last moved
        float waiting;                   // clicks not handed out yet, to smooth them
        float sign, travel, back, bend;  // the current swipe
        float hx, hy;                    // its heading
    } hand;

    struct {         // following a learned cap
        bool held, trying, rejected;
        int which, count;
        double t_first, t_pair, t_seen, t_moved;
        float spacing, spacing0, size;
        float mx, my, mx0, my0;
        float line;                      // last measured angle of the line through the feet
        double angle;                    // unwrapped anticlockwise angle since the start
        double smooth, still_at;
    } cap;
} Knob;

void knob_init(Knob *k);  // forgets the learned caps too

// One trackpad frame, t in seconds.
KnobOut knob_feed(Knob *k, double t, const KnobTouch *touches, int n, KnobHint hint);

// Lets go, and ignores whatever is on the trackpad until it lifts.
void knob_drop(Knob *k);

// Learning a new cap: feed frames while it is held still.
typedef struct {
    double t0, t_seen;
    int count;
    double spacing, size;
    float low, high;
    float progress;  // 0 to 1
} KnobLearn;

typedef enum { KNOB_LEARNING, KNOB_LEARNED, KNOB_TOO_SIMILAR } KnobLearnResult;

void knob_learn_init(KnobLearn *l);
KnobLearnResult knob_learn_feed(KnobLearn *l, const Knob *k, double t,
                                const KnobTouch *touches, int n, KnobCap *out);

// The foil check: how well does the trackpad see this cap?
typedef struct {
    int frames, seen;       // frames in total, and with both feet visible
    float low, high;        // smallest and largest spacing
    double sum;
    float line, turned;     // degrees turned while both feet were visible
    bool started;
} KnobCheck;

void knob_check_init(KnobCheck *c);
void knob_check_feed(KnobCheck *c, const KnobTouch *touches, int n);

#endif
