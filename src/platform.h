// Everything the app needs from macOS that is not a window.
// platform_mac.m is the real one. tests/platform_sim.m is a pretend trackpad.

#ifndef PLATFORM_H
#define PLATFORM_H

#include "knob.h"

#define MAX_TOUCHES 16

double pf_now(void);  // seconds, only ever goes up

// Calls back on the main thread for every trackpad frame.
// Returns NULL if it started, or a sentence saying what went wrong.
typedef void (*FrameHandler)(const KnobTouch *touches, int n, double t);
const char *pf_trackpad_start(FrameHandler handler);
void pf_trackpad_size(float *width, float *height);  // millimetres

bool pf_tick(bool strong);          // one haptic click; false if it is too soon after the last

// Apple's own haptics, or one of three strengths played on the trackpad's motor directly.
typedef enum { FIRM_APPLE, FIRM_LIGHT, FIRM_MEDIUM, FIRM_STRONG, FIRM_NONE } Firmness;
Firmness pf_firmness(Firmness wanted);  // returns what it will be
void pf_hold_pointer(bool hold);    // stop the pointer moving while the knob is in use

// The key that says a swipe is meant for the knob.
typedef enum { KEY_OPTION, KEY_CONTROL, KEY_SHIFT, KEY_COMMAND, KEY_FN, KEY_NONE } Key;
bool pf_key_down(Key key);
bool pf_button_down(void);
void pf_pointer(float *x, float *y);  // where the pointer is, in points

float pf_volume(void);              // 0 to 1, or -1 if the output has no volume control
void pf_set_volume(float volume);
bool pf_muted(void);
void pf_set_muted(bool muted);

float pf_brightness(void);          // the built-in screen, 0 to 1, or -1 if it cannot be set
void pf_set_brightness(float brightness);

bool pf_may_press_keys(bool ask);   // needs Accessibility access
void pf_press_key(int code);

#endif
