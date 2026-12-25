#include "knob.h"

#include <math.h>
#include <string.h>

// Distances in millimetres, times in seconds, angles in degrees.

static float wrap(float d) {
    d = fmodf(d, 360);
    return d > 180 ? d - 360 : d < -180 ? d + 360 : d;
}

static float line_from(float ax, float ay, float bx, float by) {
    return atan2f(by - ay, bx - ax) * 180 / (float)M_PI;
}

// ---- Fingers ----
//
// The movement of two fingers splits into going round each other (swing), moving
// along together (drift) and spreading. A turn is mostly swing. It is looked for
// in the last moments only, over a few lengths of time, so whatever the hand did
// before does not matter.
//
// The numbers were chosen against two things at once: simulated turns of every
// messy kind, and 239 recordings of ordinary and awkward touches. See tests/.

static const double SPANS[] = { 0.10, 0.20, 0.40, 0.70 };
static const float TURN = 6, SWING = 1.8f;
static const float TURN_AGAIN = 3, SWING_AGAIN = 0.9f;  // just after the last turn
static const double AGAIN = 1.2;
static const float DRIFT = 1.3f, SPREAD = 1.2f;         // allowed for each mm of swing
static const float LOOSE = 0.5f;                        // and this much for free
static const float NARROW = 10, WIDE = 100;             // how far apart two fingers can be

// Turns that look like something else have to go further.
static const float CLOSE = 26, TURN_CLOSE = 9;          // fingers this close are usually scrolling
static const float EDGE = 10, TURN_EDGE = 20;           // near the front edge it is usually a resting thumb
static const float TURN_POINTING = 9;                   // the pointer is moving
static const float TURN_PRESSED = 12;                   // the button is down

// One finger going round another that lies still.
static const float STILL = 0.35f, STILL_FOR_SURE = 1.5f; // moved less than this share of the other, or than this
static const float NARROW_ONE = 14;
static const float TURN_ONE = 9, TURN_ONE_UNSURE = 20;  // unsure: close fingers, a low thumb, or a moving pointer
static const float TURN_THUMB = 28;                     // a low thumb and a moving pointer
static const float SPREAD_ONE = 0.6f;
static const double LAND = 0.6, LAND_UNSURE = 0.25;     // both have to have landed within this

// Once it is held.
static const float DEGREES_PER_CLICK = 11.5f;           // 16 clicks in half a turn
static const float SWIPE_PER_CLICK = 4.5f;              // 16 clicks in 72 mm
static const float SWIPE_IF_ASKED = 0.75f;              // drift for each mm of swing that makes it a swipe
static const float SWIPE_AFTER_ALL = 2.5f, SWIPE_AWAY = 6;
static const double LATELY = 0.15, LATELY_SLOW = 0.6;   // how far back to look for what the hand is doing
static const float STARTED = 0.6f, STARTED_PRESSED = 3; // a finger moved this far
static const float DECIDE = 1.5f;                       // a swipe picks its direction after this
static const float REVERSE = 1.5f;                      // and turns round after going back this far
static const float HEADING = 4;
static const float CHANGE_LEAD = 0.6f;                  // the finger to go by moved less than this share of the other
static const float CIRCLE = 45, CIRCLE_WITHIN = 40;     // bending this much, this early, is a circle
static const float SURE = 2;                            // clicks; more than this was meant
static const double LIFT = 0.06;
static const double REST = 1.5;
static const double SMOOTH = 0.025;

static const double FLICKER = 0.10;                     // a contact back within this time...
static const float FLICKER_NEAR = 6;                    // ...and this near is the same one

typedef struct { float gap, turn, drift, spread, least, most; double span; int still; } Motion;

// The latest frame, or the one this many before it.
static const HandFrame *frame(const Knob *k, int ago) {
    return &k->hand.past[(k->hand.newest - ago + HAND_FRAMES) % HAND_FRAMES];
}

static const HandSpot *spot_in(const HandFrame *f, int id) {
    for (int i = 0; i < f->n; i++) if (f->spot[i].id == id) return &f->spot[i];
    return NULL;
}

// Gives every contact a lasting number and remembers the frame.
static void remember(Knob *k, double t, const KnobTouch *touches, int n) {
    bool used[HAND_CONTACTS] = { false };
    int slot[HAND_CONTACTS];
    if (n > HAND_CONTACTS) n = HAND_CONTACTS;
    for (int i = 0; i < n; i++) {
        slot[i] = -1;
        for (int f = 0; f < HAND_CONTACTS; f++)
            if (!used[f] && k->hand.finger[f].here && k->hand.finger[f].raw == touches[i].id) {
                slot[i] = f;
                used[f] = true;
                break;
            }
    }
    for (int i = 0; i < n; i++) {
        if (slot[i] >= 0) continue;
        int best = -1;
        float near = FLICKER_NEAR;
        for (int f = 0; f < HAND_CONTACTS; f++) {       // did it only flicker?
            if (used[f] || k->hand.finger[f].here || !k->hand.finger[f].id || t - k->hand.finger[f].t > FLICKER) continue;
            float d = hypotf(k->hand.finger[f].x - touches[i].x, k->hand.finger[f].y - touches[i].y);
            if (d < near) { near = d; best = f; }
        }
        if (best < 0) {                                 // no, so take the slot that has been free longest
            for (int f = 0; f < HAND_CONTACTS; f++) {
                if (used[f]) continue;
                bool better = best < 0 || k->hand.finger[f].here < k->hand.finger[best].here
                    || (k->hand.finger[f].here == k->hand.finger[best].here && k->hand.finger[f].t < k->hand.finger[best].t);
                if (better) best = f;
            }
            k->hand.finger[best].id = ++k->hand.next_id;
            k->hand.finger[best].since = t;
        }
        slot[i] = best;
        used[best] = true;
    }
    k->hand.newest = (k->hand.newest + 1) % HAND_FRAMES;
    if (k->hand.count < HAND_FRAMES) k->hand.count++;
    HandFrame *now = &k->hand.past[k->hand.newest];
    now->t = t;
    now->n = n;
    for (int f = 0; f < HAND_CONTACTS; f++) if (!used[f]) k->hand.finger[f].here = false;
    for (int i = 0; i < n; i++) {
        int f = slot[i];
        k->hand.finger[f].here = true;
        k->hand.finger[f].raw = touches[i].id;
        k->hand.finger[f].x = touches[i].x;
        k->hand.finger[f].y = touches[i].y;
        k->hand.finger[f].t = t;
        now->spot[i] = (HandSpot){ k->hand.finger[f].id, touches[i].x, touches[i].y };
    }
}

static double landed(const Knob *k, int id) {
    for (int f = 0; f < HAND_CONTACTS; f++) if (k->hand.finger[f].id == id) return k->hand.finger[f].since;
    return 0;
}

// How two fingers moved against each other over the last `span` seconds.
// Drift and spread are the furthest they got, not where they ended up, or a
// scroll up and back down would look like standing still.
static bool motion_of(const Knob *k, int a, int b, double span, Motion *m) {
    const HandFrame *now = frame(k, 0);
    const HandSpot *na = spot_in(now, a), *nb = spot_in(now, b);
    if (!na || !nb) return false;
    float line = line_from(na->x, na->y, nb->x, nb->y), turn = 0;
    float gap = hypotf(nb->x - na->x, nb->y - na->y), gaps = gap;
    float drift = 0, spread = 0, da = 0, db = 0;
    int frames = 1;
    double from = now->t;
    for (int i = 1; i < k->hand.count; i++) {
        const HandFrame *f = frame(k, i);
        if (now->t - f->t > span) break;
        const HandSpot *pa = spot_in(f, a), *pb = spot_in(f, b);
        if (!pa || !pb) {
            if (from - f->t > FLICKER) break;
            continue;
        }
        float l = line_from(pa->x, pa->y, pb->x, pb->y), g = hypotf(pb->x - pa->x, pb->y - pa->y);
        turn += wrap(line - l);
        line = l;
        gaps += g;
        frames++;
        drift = fmaxf(drift, hypotf(na->x + nb->x - pa->x - pb->x, na->y + nb->y - pa->y - pb->y) / 2);
        spread = fmaxf(spread, fabsf(gap - g));
        da = fmaxf(da, hypotf(na->x - pa->x, na->y - pa->y));
        db = fmaxf(db, hypotf(nb->x - pb->x, nb->y - pb->y));
        from = f->t;
    }
    m->gap = gaps / frames;
    m->turn = -turn;                                     // clockwise is positive
    m->drift = drift;
    m->spread = spread;
    m->least = fminf(da, db);
    m->most = fmaxf(da, db);
    m->still = da < db ? a : b;
    m->span = now->t - from;
    return true;
}

static float swing_of(const Motion *m) { return m->gap / 2 * fabsf(m->turn) * (float)M_PI / 180; }

static bool is_turn(const Knob *k, int a, int b, const Motion *m, bool again, KnobHint hint) {
    const HandFrame *now = frame(k, 0);
    float need = again ? TURN_AGAIN : TURN, spread = SPREAD, swing = swing_of(m);
    if (m->gap < NARROW || m->gap > WIDE) return false;
    if (m->gap < CLOSE) need = again ? TURN : TURN_CLOSE;
    if (fminf(spot_in(now, a)->y, spot_in(now, b)->y) < EDGE) need = TURN_EDGE;
    if (m->least < m->most * STILL || m->least < STILL_FOR_SURE) {
        // One finger goes round the other. That is a fair way to turn a knob,
        // but it is also what pointing with a resting thumb looks like, and
        // scrolling with a third finger lying still. With the button down it is
        // a drag.
        if (hint.pressed) return false;
        bool low = spot_in(now, m->still)->y < EDGE, unsure = low || hint.pointing || m->gap < CLOSE;
        // The two have to land together, unless this one stayed while the other took a new grip.
        bool stayed = again && (m->still == k->hand.a || m->still == k->hand.b);
        double apart = fabs(landed(k, a) - landed(k, b));
        if (m->gap < NARROW_ONE || (!stayed && apart > (unsure ? LAND_UNSURE : LAND))) return false;
        for (int i = 0; i < now->n; i++) {
            int other = now->spot[i].id;
            Motion o;
            if (other == a || other == b || !motion_of(k, m->still, other, m->span, &o)) continue;
            if (o.most > STILL_FOR_SURE) return false;
        }
        need = fmaxf(need, low && hint.pointing ? TURN_THUMB : unsure ? TURN_ONE_UNSURE : TURN_ONE);
        spread = SPREAD_ONE;
    } else {
        if (hint.pointing) need = fmaxf(need, TURN_POINTING);
        if (hint.pressed) need = fmaxf(need, TURN_PRESSED);
    }
    return fabsf(m->turn) >= need && swing >= (again ? SWING_AGAIN : SWING)
        && m->drift <= swing * DRIFT + LOOSE && m->spread <= swing * spread + LOOSE;
}

// The turn that is going on, if any: how far it has come, in degrees.
static float find_turn(Knob *k, double t, KnobHint hint) {
    const HandFrame *now = frame(k, 0);
    bool again = t - k->hand.t_ended < AGAIN;
    float best = 0, turn = 0;
    for (int i = 0; i < now->n; i++) for (int j = i + 1; j < now->n; j++)
        for (unsigned s = 0; s < sizeof SPANS / sizeof *SPANS; s++) {
            int a = now->spot[i].id, b = now->spot[j].id;
            Motion m;
            if (!motion_of(k, a, b, SPANS[s], &m) || swing_of(&m) <= best || !is_turn(k, a, b, &m, again, hint)) continue;
            best = swing_of(&m);
            turn = m.turn;
            k->hand.a = a;
            k->hand.b = b;
        }
    return turn;
}

// Which two fingers to follow. If it was asked for: two that both move, or else
// the closest, because a palm lies further off. Otherwise the two that turn most.
static void choose_two(Knob *k) {
    const HandFrame *now = frame(k, 0);
    float best = -1e9f;
    for (int i = 0; i < now->n; i++) for (int j = i + 1; j < now->n; j++) {
        Motion m;
        if (!motion_of(k, now->spot[i].id, now->spot[j].id, LATELY, &m)) continue;
        float score = k->hand.asked ? 10 * m.least + m.most - 0.1f * m.gap : swing_of(&m);
        if (score > best) { best = score; k->hand.a = now->spot[i].id; k->hand.b = now->spot[j].id; }
    }
}

// A swipe has a direction, right or up for more. Following a curve keeps it, so
// going round in circles works too. Going back takes away again. Returns how far
// it went in mm, more positive.
static float swipe(Knob *k, float dx, float dy) {
    float len = hypotf(k->hand.hx, k->hand.hy);
    if (k->hand.sign == 0) {
        k->hand.hx += dx;
        k->hand.hy += dy;
        len = hypotf(k->hand.hx, k->hand.hy);
        if (len < DECIDE) return 0;
        k->hand.sign = (fabsf(k->hand.hx) > fabsf(k->hand.hy) ? k->hand.hx : k->hand.hy) > 0 ? 1 : -1;
        k->hand.travel = len;
        return k->hand.sign * len;                       // nothing is lost while deciding
    }
    // Only movement along the heading counts, so trembling adds up to nothing.
    float ahead = (dx * k->hand.hx + dy * k->hand.hy) / len, went = k->hand.sign * ahead;
    k->hand.back = fmaxf(0, k->hand.back - ahead);
    if (ahead < -0.5f * hypotf(dx, dy)) {
        if (k->hand.back > REVERSE) {                    // back is the new ahead
            k->hand.sign = -k->hand.sign;
            k->hand.hx = -k->hand.hx;
            k->hand.hy = -k->hand.hy;
            k->hand.back = k->hand.bend = 0;
            k->hand.travel = CIRCLE_WITHIN;
        }
        return went;
    }
    float before = line_from(0, 0, k->hand.hx, k->hand.hy);
    k->hand.hx += dx;
    k->hand.hy += dy;
    len = hypotf(k->hand.hx, k->hand.hy);
    if (len > HEADING) { k->hand.hx *= HEADING / len; k->hand.hy *= HEADING / len; }
    if (k->hand.travel < CIRCLE_WITHIN) {
        // A tight curve at the start is a circle. Then clockwise means more,
        // wherever on the circle it began.
        k->hand.travel += ahead;
        k->hand.bend += wrap(line_from(0, 0, k->hand.hx, k->hand.hy) - before);
        if (fabsf(k->hand.bend) > CIRCLE) {
            k->hand.sign = k->hand.bend < 0 ? 1 : -1;
            k->hand.travel = CIRCLE_WITHIN;
        }
    }
    return went;
}

static void hold(Knob *k, double t, bool asked, float turned, KnobOut *out) {
    k->hand.held = true;
    k->hand.asked = asked;
    k->hand.moving = !asked;
    k->hand.sliding = false;
    k->hand.waiting = turned / DEGREES_PER_CLICK;        // what it took to recognise is not lost
    k->hand.t_both = k->hand.t_moved = t;
    out->began = true;
}

// Follows the two fingers that hold the knob. Returns false once it is over.
static bool follow(Knob *k, double t, int n, KnobHint hint, KnobOut *out) {
    if (hint.asked) k->hand.asked = true;
    if (n >= 2 && (!k->hand.moving || t - k->hand.t_both > FLICKER)) choose_two(k);
    const HandSpot *na = spot_in(frame(k, 0), k->hand.a), *nb = spot_in(frame(k, 0), k->hand.b);
    const HandSpot *pa = NULL, *pb = NULL;               // where they were when both were last seen
    for (int i = 1; i < k->hand.count && t - frame(k, i)->t < FLICKER && !(pa && pb); i++) {
        pa = spot_in(frame(k, i), k->hand.a);
        pb = spot_in(frame(k, i), k->hand.b);
    }
    if (na && nb) k->hand.t_both = t;
    if (na && nb && pa && pb) {
        Motion m;
        motion_of(k, k->hand.a, k->hand.b, LATELY, &m);
        if (!k->hand.asked && m.drift > SWIPE_AWAY && m.drift > swing_of(&m) * SWIPE_AFTER_ALL) {
            out->mistake = true;                         // it became an ordinary swipe, so let it be one
            return false;
        }
        if (k->hand.asked && m.drift < LOOSE && swing_of(&m) < LOOSE)
            motion_of(k, k->hand.a, k->hand.b, LATELY_SLOW, &m);
        float swing = swing_of(&m);
        bool slide = k->hand.asked && m.drift > LOOSE
            && m.drift > swing * SWIPE_IF_ASKED * (k->hand.sliding ? 0.7f : 1);
        if (slide && !k->hand.sliding) {
            k->hand.sign = k->hand.travel = k->hand.back = k->hand.bend = k->hand.hx = k->hand.hy = 0;
            k->hand.lead = 0;
        }
        k->hand.sliding = slide;
        if (!k->hand.moving && m.most > (hint.pressed ? STARTED_PRESSED : STARTED)) {
            if (hint.pressed && m.least < m.most * STILL) {  // one finger presses and the other drags
                k->wait = true;
                return false;
            }
            k->hand.moving = true;
        }
        if (swing > 0.5f || m.drift > 0.8f) k->hand.t_moved = t;
        if (slide) {
            // Go by the finger that moves most, as the other may rest. But do not
            // hop between them, or only the forward half of a tremble would count.
            if (k->hand.lead == m.still && m.least < m.most * CHANGE_LEAD) k->hand.lead = 0;
            if (!k->hand.lead) k->hand.lead = m.still == k->hand.a ? k->hand.b : k->hand.a;
            const HandSpot *to = k->hand.lead == k->hand.a ? na : nb, *from = k->hand.lead == k->hand.a ? pa : pb;
            k->hand.waiting += swipe(k, to->x - from->x, to->y - from->y) / SWIPE_PER_CLICK;
        } else {
            k->hand.waiting -= wrap(line_from(na->x, na->y, nb->x, nb->y) - line_from(pa->x, pa->y, pb->x, pb->y))
                / DEGREES_PER_CLICK;
        }
    }
    if (t - k->hand.t_both > (n == 0 ? LIFT : FLICKER)) return false;
    return t - k->hand.t_moved < REST || (hint.asked && n >= 2);
}

static void feed_hand(Knob *k, double t, const KnobTouch *touches, int n, KnobHint hint, bool may_begin, KnobOut *out) {
    double before = k->hand.count ? frame(k, 0)->t : t;
    remember(k, t, touches, n);
    if (k->hand.held) {
        if (!follow(k, t, n, hint, out)) {
            k->hand.held = false;
            k->hand.t_ended = out->mistake ? -1e9 : t;   // no head start for the next one after a mistake
            k->hand.count = 1;                           // forget the past, or the same turn could count twice
            out->ended = true;
            if (k->hand.moving) out->move = k->hand.waiting;  // finish what was still waiting
        }
    } else if (n >= 2 && may_begin) {
        float turned = hint.asked || k->only_asked ? 0 : find_turn(k, t, hint);
        if (hint.asked || turned != 0) hold(k, t, hint.asked, turned, out);
    }
    if (k->hand.held && k->hand.moving) {
        float give = k->hand.waiting * (float)(1 - exp(-(t - before) / SMOOTH));
        out->move += give;
        k->hand.waiting -= give;
    }
    out->held = k->hand.held;
}

static void forget_hand(Knob *k) {
    memset(&k->hand, 0, sizeof k->hand);
    k->hand.t_ended = -1e9;
}

// ---- Learned caps ----

static const float MIN_SPACING = 12, MAX_SPACING = 45;  // between the feet of a cap
static const float CAP_MATCH = 1.0f;       // how close a spacing must be to a learned cap
static const float DROP_MATCH = 0.5f;      // closer still to pick it up without a turn
static const float CAP_APART = 2.5f;       // learned caps must differ by at least this
static const float START_TURN = 10;        // a turn this large picks up a cap
static const float START_JUMP = 5;         // moving this far in one frame means other contacts
static const float START_STRETCH = 1.5f;   // ...if it kept its shape
static const float START_DRIFT = 0.7f;     // ...and turned round its middle: drift for each mm of swing
static const float SCROLL_DRIFT = 6;       // moving this far first means scrolling
static const float PINCH_STRETCH = 3;      // changing this much first means pinching
static const double LAND_TOGETHER = 0.12;  // both feet of a dropped cap land this close
static const double DROP_STILL = 0.15;     // and rest this long
static const float DROP_DRIFT = 1;
static const double GAP_TRYING = 0.08;     // a foot may flicker this long before pick-up
static const double GAP_HELD = 0.25;       // and this long while held
static const double CAP_REST = 2;          // a cap that has not turned for this long is let go
static const double CAP_REST_TURN = 1.5;
static const float HELD_STRETCH = 2.5f;
static const float HELD_JUMP = 15;
static const double CAP_SMOOTH = 0.012;

typedef struct { float spacing, mx, my, line, size; } Pair;

static Pair make_pair_of(const KnobTouch *a, const KnobTouch *b) {
    Pair p = { hypotf(b->x - a->x, b->y - a->y), (a->x + b->x) / 2, (a->y + b->y) / 2,
               line_from(a->x, a->y, b->x, b->y), (a->size + b->size) / 2 };
    return p;
}

// The feet look alike, so the line through them repeats every 180 degrees.
static float line_change(float from, float to) {
    float d = fmodf(to - from, 180);
    if (d > 90) d -= 180;
    if (d < -90) d += 180;
    return d;
}

static int match_cap(const Knob *k, float spacing, float miss) {
    int best = -1;
    for (int i = 0; i < k->ncaps; i++) {
        float d = fabsf(k->caps[i].spacing - spacing);
        if (d <= miss) { miss = d; best = i; }
    }
    return best;
}

// Picks the two contacts that are most likely the cap. Other contacts, such as
// a knuckle resting beside it, are ignored.
static bool find_pair(const Knob *k, const KnobTouch *t, int n, Pair *out) {
    float best = 1e9f;
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            Pair p = make_pair_of(&t[i], &t[j]);
            float miss;
            if (k->cap.held) {
                miss = fabsf(p.spacing - k->cap.spacing);
                if (miss > HELD_STRETCH) continue;
                float jump = hypotf(p.mx - k->cap.mx, p.my - k->cap.my);
                if (jump > HELD_JUMP) continue;
                miss += jump * 0.2f;
            } else {
                miss = 1e9f;
                for (int c = 0; c < k->ncaps; c++)
                    miss = fminf(miss, fabsf(k->caps[c].spacing - p.spacing));
                if (miss > START_STRETCH) continue;
            }
            if (miss < best) { best = miss; *out = p; }
        }
    }
    return best < 1e9f;
}

static void pick_up(Knob *k, double t, int which, KnobOut *out) {
    k->cap.held = true;
    k->cap.trying = false;
    k->cap.which = which;
    k->cap.spacing = k->caps[which].spacing;
    k->cap.smooth = 0;
    k->cap.t_seen = t;
    k->cap.t_moved = t;
    k->cap.still_at = k->cap.angle;
    out->began = true;
}

static void turn_cap(Knob *k, double dt, KnobOut *out) {
    double before = k->cap.smooth;
    k->cap.smooth += (k->cap.angle - k->cap.smooth) * (1 - exp(-dt / CAP_SMOOTH));
    out->move = (float)((before - k->cap.smooth) * KNOB_CLICKS_PER_TURN / 360);  // clockwise is positive
}

// Follows learned caps. Returns true while it has a claim on what is touching.
static bool feed_cap(Knob *k, double t, const KnobTouch *touches, int n, KnobOut *out) {
    Pair p = { 0, 0, 0, 0, 0 };
    bool found = find_pair(k, touches, n, &p);

    if (k->cap.held) {
        if (found) {
            k->cap.angle += line_change(k->cap.line, p.line);
            k->cap.line = p.line;
            k->cap.mx = p.mx;
            k->cap.my = p.my;
            k->cap.t_seen = t;
        }
        turn_cap(k, t - k->t_last, out);
        if (fabs(k->cap.angle - k->cap.still_at) > CAP_REST_TURN) {
            k->cap.still_at = k->cap.angle;
            k->cap.t_moved = t;
        }
        if (!found && t - k->cap.t_seen > GAP_HELD) {
            k->cap.held = false;
            k->cap.rejected = n > 0;  // whatever is still there has to lift first
            out->ended = true;
        } else if (t - k->cap.t_moved > CAP_REST) {
            // Some trackpads see a cap with no hand on it. Do not hold the
            // pointer for as long as it lies there: let go until it turns again.
            k->cap.held = false;
            k->cap.t_first = -1e9;    // long ago, so it does not count as just dropped
            out->ended = true;
        }
        return true;
    }
    if (n == 0) {
        if (k->cap.trying && t - k->cap.t_seen > GAP_TRYING) k->cap.trying = false;
        if (!k->cap.trying) { k->cap.rejected = false; k->cap.t_first = 0; }
        return k->cap.trying;
    }
    if (k->cap.t_first == 0) k->cap.t_first = t;
    if (k->cap.trying && !found && t - k->cap.t_seen > GAP_TRYING) k->cap.trying = false;
    if (!found || k->cap.rejected) return k->cap.trying;

    if (k->cap.trying && hypotf(p.mx - k->cap.mx, p.my - k->cap.my) > START_JUMP) k->cap.trying = false;
    if (!k->cap.trying) {
        k->cap.trying = true;
        k->cap.t_pair = t;
        k->cap.count = 0;
        k->cap.spacing = 0;
        k->cap.size = 0;
        k->cap.spacing0 = p.spacing;
        k->cap.mx0 = p.mx;
        k->cap.my0 = p.my;
        k->cap.line = p.line;
        k->cap.angle = 0;
    }
    k->cap.angle += line_change(k->cap.line, p.line);
    k->cap.line = p.line;
    k->cap.mx = p.mx;
    k->cap.my = p.my;
    k->cap.t_seen = t;
    k->cap.count++;
    k->cap.spacing += (p.spacing - k->cap.spacing) / k->cap.count;  // running averages
    k->cap.size += (p.size - k->cap.size) / k->cap.count;

    float drift = hypotf(p.mx - k->cap.mx0, p.my - k->cap.my0);
    float stretch = fabsf(p.spacing - k->cap.spacing0);
    float swing = k->cap.spacing / 2 * (float)(fabs(k->cap.angle) * M_PI / 180);
    int match = match_cap(k, k->cap.spacing, CAP_MATCH);
    int dropped = match_cap(k, k->cap.spacing, DROP_MATCH);
    if (dropped >= 0 && (k->cap.size < k->caps[dropped].size * 0.6f ||
                         k->cap.size > k->caps[dropped].size * 1.6f)) dropped = -1;

    if (drift > SCROLL_DRIFT || stretch > PINCH_STRETCH) {
        k->cap.rejected = true;
        k->cap.trying = false;
    } else if (dropped >= 0 && k->cap.t_pair - k->cap.t_first < LAND_TOGETHER
               && t - k->cap.t_pair > DROP_STILL && drift < DROP_DRIFT) {
        pick_up(k, t, dropped, out);
    } else if (match >= 0 && fabs(k->cap.angle) >= START_TURN && stretch <= START_STRETCH
               && drift < swing * START_DRIFT) {
        pick_up(k, t, match, out);
    }
    return k->cap.held || (match >= 0 && k->cap.trying);
}

// ---- Both together ----

static const double CLICK_AT = 0.6;  // over 0.5, so a knob resting on an edge cannot chatter

void knob_init(Knob *k) {
    memset(k, 0, sizeof *k);
    forget_hand(k);
}

void knob_drop(Knob *k) {
    k->cap.held = k->cap.trying = false;
    k->wait = true;
    forget_hand(k);
}

KnobOut knob_feed(Knob *k, double t, const KnobTouch *touches, int n, KnobHint hint) {
    KnobOut out;
    memset(&out, 0, sizeof out);
    out.cap = -1;
    if (t < k->t_last) t = k->t_last;
    if (k->wait && n == 0) k->wait = false;
    if (!k->wait) {
        bool claimed = k->ncaps > 0 && !k->hand.held && feed_cap(k, t, touches, n, &out);
        if (k->cap.held || out.ended) {
            out.held = k->cap.held;
            out.cap = k->cap.which;
        } else {
            feed_hand(k, t, touches, n, hint, hint.asked || !claimed, &out);  // a cap gets the first chance
        }
    }
    k->t_last = t;
    if (out.began) { k->turned = 0; k->notch = 0; }
    k->turned += out.move;
    while (k->turned > k->notch + CLICK_AT) { k->notch++; out.clicks++; }
    while (k->turned < k->notch - CLICK_AT) { k->notch--; out.clicks--; }
    out.turned = k->turned;
    bool in_use = out.held || out.ended;
    out.sure = in_use && (out.cap >= 0 || (k->hand.asked && k->hand.moving) || fabsf(k->turned) > SURE);
    out.mistake = out.mistake && !out.sure;
    return out;
}

// ---- Learning a cap ----

void knob_learn_init(KnobLearn *l) { memset(l, 0, sizeof *l); }

KnobLearnResult knob_learn_feed(KnobLearn *l, const Knob *k, double t,
                                const KnobTouch *touches, int n, KnobCap *out) {
    static const double HOLD = 1.2;
    if (n != 2) {
        if (l->count && t - l->t_seen > GAP_TRYING) knob_learn_init(l);
        return KNOB_LEARNING;
    }
    Pair p = make_pair_of(&touches[0], &touches[1]);
    float low = l->count ? fminf(l->low, p.spacing) : p.spacing;
    float high = l->count ? fmaxf(l->high, p.spacing) : p.spacing;
    if (p.spacing < MIN_SPACING || p.spacing > MAX_SPACING || high - low > 1.2f) {
        knob_learn_init(l);
        return KNOB_LEARNING;
    }
    if (l->count == 0) l->t0 = t;
    l->low = low;
    l->high = high;
    l->t_seen = t;
    l->count++;
    l->spacing += p.spacing;
    l->size += p.size;
    l->progress = (float)fmin(1, (t - l->t0) / HOLD);
    if (l->progress < 1 || l->count < 30) return KNOB_LEARNING;

    out->spacing = (float)(l->spacing / l->count);
    out->size = (float)(l->size / l->count);
    knob_learn_init(l);
    for (int i = 0; i < k->ncaps; i++)
        if (fabsf(k->caps[i].spacing - out->spacing) < CAP_APART) return KNOB_TOO_SIMILAR;
    return KNOB_LEARNED;
}

// ---- The foil check ----

void knob_check_init(KnobCheck *c) { memset(c, 0, sizeof *c); }

void knob_check_feed(KnobCheck *c, const KnobTouch *touches, int n) {
    c->frames++;
    if (n != 2) return;
    Pair p = make_pair_of(&touches[0], &touches[1]);
    c->low = c->started ? fminf(c->low, p.spacing) : p.spacing;
    c->high = c->started ? fmaxf(c->high, p.spacing) : p.spacing;
    if (c->started) c->turned -= line_change(c->line, p.line);
    c->started = true;
    c->line = p.line;
    c->sum += p.spacing;
    c->seen++;
}
