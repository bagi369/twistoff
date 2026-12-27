#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreAudio/CoreAudio.h>
#include <dlfcn.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "platform.h"

double pf_now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }

// ---- Trackpad ----
//
// macOS has no public way to see raw contacts, so this uses the private
// MultitouchSupport framework, found at run time. It needs no permission.
// The layout was worked out by others; see "Thanks" in the README.

typedef struct {
    int frame;
    double timestamp;
    int identifier, state, finger, hand;
    float x, y, vx, vy;          // 0 to 1 across the trackpad
    float size, pressure, angle, major, minor;
    float mm[4];
    int unknown[2];
    float density;
} Contact;
_Static_assert(sizeof(Contact) == 96, "a contact is 96 bytes");

typedef void *Device;
typedef int (*ContactCallback)(Device, Contact *, int, double, int);

static CFArrayRef (*DeviceCreateList)(void);
static bool (*DeviceIsBuiltIn)(Device);
static int (*DeviceGetSensorSurfaceDimensions)(Device, int *, int *);
static void (*RegisterContactFrameCallback)(Device, ContactCallback);
static void (*UnregisterContactFrameCallback)(Device, ContactCallback);
static int (*DeviceStart)(Device, int);
static int (*DeviceStop)(Device);
static int (*DeviceGetDeviceID)(Device, uint64_t *);
static CFTypeRef (*ActuatorCreateFromDeviceID)(uint64_t);
static int (*ActuatorOpen)(CFTypeRef, uint32_t);
static int (*ActuatorClose)(CFTypeRef);
static int (*ActuatorActuate)(CFTypeRef, int32_t, uint32_t, float, float);

static FrameHandler frame_handler;
static CFArrayRef devices;
static Device device;
static float width_mm = 125, height_mm = 78;

typedef struct { KnobTouch touches[MAX_TOUCHES]; int n; double t; } Frame;

static void deliver(void *context) {
    Frame *f = context;
    frame_handler(f->touches, f->n, f->t);
    free(f);
}

static int on_contacts(Device d, Contact *c, int n, double timestamp, int frame) {
    (void)d; (void)timestamp; (void)frame;
    Frame *f = calloc(1, sizeof *f);
    if (!f) return 0;
    f->t = pf_now();
    for (int i = 0; i < n && f->n < MAX_TOUCHES; i++) {
        // A macOS update could change the layout. Drop anything that is not on the trackpad.
        if (!(c[i].x > -0.2f && c[i].x < 1.2f && c[i].y > -0.2f && c[i].y < 1.2f)) continue;
        f->touches[f->n++] = (KnobTouch){ c[i].x * width_mm, c[i].y * height_mm, c[i].size, c[i].state, c[i].identifier };
    }
    dispatch_async_f(dispatch_get_main_queue(), f, deliver);
    return 0;
}

static const char *open_trackpad(void) {
    if (device) {
        UnregisterContactFrameCallback(device, on_contacts);
        DeviceStop(device);
        device = NULL;
    }
    if (devices) CFRelease(devices);
    devices = DeviceCreateList();
    CFIndex count = devices ? CFArrayGetCount(devices) : 0;
    if (count == 0) return "No trackpad found.";
    for (CFIndex i = 0; i < count; i++) {
        Device d = (Device)CFArrayGetValueAtIndex(devices, i);
        if (i == 0 || (DeviceIsBuiltIn && DeviceIsBuiltIn(d))) device = d;
    }
    int w = 0, h = 0;
    if (DeviceGetSensorSurfaceDimensions) DeviceGetSensorSurfaceDimensions(device, &w, &h);
    if (w < h) { int swap = w; w = h; h = swap; }          // every trackpad is wider than it is tall
    if (w > 5000 && w < 25000 && h > 3000 && h < 20000) {  // hundredths of a millimetre
        width_mm = w / 100.0f;
        height_mm = h / 100.0f;
    }
    RegisterContactFrameCallback(device, on_contacts);
    if (DeviceStart(device, 0) != 0) return "The trackpad would not start.";
    return NULL;
}

const char *pf_trackpad_start(FrameHandler handler) {
    frame_handler = handler;
    void *mt = dlopen("/System/Library/PrivateFrameworks/MultitouchSupport.framework/MultitouchSupport", RTLD_NOW);
    if (!mt) return "This version of macOS has no MultitouchSupport framework.";
#define FIND(name) *(void **)&name = dlsym(mt, "MT" #name)
    FIND(DeviceCreateList);
    FIND(DeviceIsBuiltIn);
    FIND(DeviceGetSensorSurfaceDimensions);
    FIND(RegisterContactFrameCallback);
    FIND(UnregisterContactFrameCallback);
    FIND(DeviceStart);
    FIND(DeviceStop);
    FIND(DeviceGetDeviceID);
    FIND(ActuatorCreateFromDeviceID);
    FIND(ActuatorOpen);
    FIND(ActuatorClose);
    FIND(ActuatorActuate);
#undef FIND
    if (!DeviceCreateList || !RegisterContactFrameCallback || !UnregisterContactFrameCallback
        || !DeviceStart || !DeviceStop) return "This version of macOS has changed the trackpad functions.";

    // macOS slows down apps that show no window, and this one shows none until
    // it is needed. Ask to be left at full speed. It does nothing while nobody
    // touches the trackpad, and the Mac can still sleep.
    static id<NSObject> awake;
    awake = [[NSProcessInfo processInfo] beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                           reason:@"Following the trackpad"];
    (void)awake;

    // Contacts stop arriving after sleep until the trackpad is opened again.
    [[[NSWorkspace sharedWorkspace] notificationCenter]
        addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:[NSOperationQueue mainQueue]
                usingBlock:^(NSNotification *note) {
        (void)note;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            const char *problem = open_trackpad();
            if (problem) NSLog(@"%s", problem);
        });
    }];
    return open_trackpad();
}

void pf_trackpad_size(float *width, float *height) {
    *width = width_mm;
    *height = height_mm;
}

// ---- Clicks, keys and pointer ----

// Apple's public haptics are the careful choice, but macOS is known to skip
// them for apps in the background. Firm clicks ask the motor for one of its own
// built-in clicks instead, at normal strength, through a private call.
static Firmness firmness;
static CFTypeRef actuator;
static dispatch_queue_t motor;

// The motor's own clicks by number, and how often: 3 is light, 4 is medium and 6 is strong.
// Nothing is stronger than 6, so there a strong click is two in quick succession.
static const int kMotor[][2][2] = {
    [FIRM_LIGHT] = { { 3, 1 }, { 4, 1 } },
    [FIRM_MEDIUM] = { { 4, 1 }, { 6, 1 } },
    [FIRM_STRONG] = { { 6, 1 }, { 6, 2 } },
};

static void play(void *context) {
    const int *click = context;
    uint64_t id = 0;
    if (!actuator && device && DeviceGetDeviceID(device, &id) == 0) {
        actuator = ActuatorCreateFromDeviceID(id);
        if (actuator) ActuatorOpen(actuator, 0);
    }
    if (!actuator) return;
    for (int i = 0; i < click[1]; i++) {
        if (i) usleep(15000);
        ActuatorActuate(actuator, click[0], 0, 0, 0);
        // On M3 an open motor is reported to play only once.
        ActuatorClose(actuator);
        ActuatorOpen(actuator, 0);
    }
}

Firmness pf_firmness(Firmness wanted) {
    bool can = DeviceGetDeviceID && ActuatorCreateFromDeviceID && ActuatorOpen && ActuatorClose && ActuatorActuate;
    firmness = can || wanted == FIRM_NONE ? wanted : FIRM_APPLE;
    if (!motor) motor = dispatch_queue_create("twistoff.motor", DISPATCH_QUEUE_SERIAL);
    return firmness;
}

bool pf_tick(bool strong) {
    static double last;
    double now = pf_now();
    if (now - last < 0.03 && !strong) return false;  // faster than this is a buzz, not clicks
    last = now;
    if (firmness == FIRM_NONE) return true;
    if (firmness != FIRM_APPLE) {
        dispatch_async_f(motor, (void *)&kMotor[firmness][strong], play);
        return true;
    }
    [[NSHapticFeedbackManager defaultPerformer]
        performFeedbackPattern:strong ? NSHapticFeedbackPatternLevelChange : NSHapticFeedbackPatternAlignment
               performanceTime:NSHapticFeedbackPerformanceTimeNow];
    return true;
}

void pf_hold_pointer(bool hold) { CGAssociateMouseAndMouseCursorPosition(!hold); }

bool pf_key_down(Key key) {
    static const NSEventModifierFlags flags[] = {
        [KEY_OPTION] = NSEventModifierFlagOption, [KEY_CONTROL] = NSEventModifierFlagControl,
        [KEY_SHIFT] = NSEventModifierFlagShift, [KEY_COMMAND] = NSEventModifierFlagCommand,
        [KEY_FN] = NSEventModifierFlagFunction,
    };
    return key < KEY_NONE && ([NSEvent modifierFlags] & flags[key]) != 0;
}
bool pf_button_down(void) { return [NSEvent pressedMouseButtons] != 0; }

void pf_pointer(float *x, float *y) {
    NSPoint p = [NSEvent mouseLocation];
    *x = p.x;
    *y = p.y;
}

// ---- Sliders ----

// Some outputs, Bluetooth ones above all, take their time. So setting a value
// happens on the side, and if that falls behind only the latest one is sent.
typedef struct {
    _Atomic float wanted;  // on its way, or -1
    void (*send)(float value);
} Slider;

static void send_latest(void *context) {
    Slider *s = context;
    float value = atomic_exchange(&s->wanted, -1);
    if (value >= 0) s->send(value);
}

static void slide(Slider *s, float value) {
    static dispatch_queue_t side;
    if (!side) side = dispatch_queue_create("twistoff.slider", DISPATCH_QUEUE_SERIAL);
    if (atomic_exchange(&s->wanted, fminf(1, fmaxf(0, value))) < 0) dispatch_async_f(side, s, send_latest);
}

// ---- Volume ----

static AudioObjectID output_device(void) {
    AudioObjectPropertyAddress where = { kAudioHardwarePropertyDefaultOutputDevice,
                                         kAudioObjectPropertyScopeGlobal, 0 };
    AudioObjectID found = kAudioObjectUnknown;
    UInt32 size = sizeof found;
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &where, 0, NULL, &size, &found);
    return found;
}

// 'vmvc' is the volume the menu bar slider shows, whatever channels the device has.
static AudioObjectPropertyAddress volume_address = { 'vmvc', kAudioObjectPropertyScopeOutput, 0 };
static AudioObjectPropertyAddress mute_address = { kAudioDevicePropertyMute, kAudioObjectPropertyScopeOutput, 0 };

static void send_volume(float value) {
    Float32 v = value;
    AudioObjectSetPropertyData(output_device(), &volume_address, 0, NULL, sizeof v, &v);
}

static Slider volume_slider = { -1, send_volume };
void pf_set_volume(float volume) { slide(&volume_slider, volume); }

float pf_volume(void) {
    Float32 volume = atomic_load(&volume_slider.wanted);
    if (volume >= 0) return volume;  // still on its way to the output
    UInt32 size = sizeof volume;
    AudioObjectID out = output_device();
    if (!AudioObjectHasProperty(out, &volume_address)) return -1;
    if (AudioObjectGetPropertyData(out, &volume_address, 0, NULL, &size, &volume) != noErr) return -1;
    return volume;
}

bool pf_muted(void) {
    UInt32 muted = 0, size = sizeof muted;
    AudioObjectID out = output_device();
    if (!AudioObjectHasProperty(out, &mute_address)) return false;
    AudioObjectGetPropertyData(out, &mute_address, 0, NULL, &size, &muted);
    return muted != 0;
}

void pf_set_muted(bool muted) {
    UInt32 value = muted;
    AudioObjectID out = output_device();
    if (AudioObjectHasProperty(out, &mute_address))
        AudioObjectSetPropertyData(out, &mute_address, 0, NULL, sizeof value, &value);
}

// ---- Brightness ----
//
// There is no public call for this either. The private DisplayServices framework
// is what the brightness keys use. It only knows the built-in screen here.

static int (*DisplayServicesGetBrightness)(CGDirectDisplayID, float *);
static int (*DisplayServicesSetBrightness)(CGDirectDisplayID, float);

static CGDirectDisplayID built_in_screen(void) {
    CGDirectDisplayID all[16];
    uint32_t n = 0;
    if (CGGetOnlineDisplayList(16, all, &n) != kCGErrorSuccess) return 0;
    for (uint32_t i = 0; i < n; i++) if (CGDisplayIsBuiltin(all[i])) return all[i];
    return 0;
}

static void send_brightness(float value) {
    CGDirectDisplayID screen = built_in_screen();
    if (screen && DisplayServicesSetBrightness) DisplayServicesSetBrightness(screen, value);
}

static Slider brightness_slider = { -1, send_brightness };
void pf_set_brightness(float brightness) { slide(&brightness_slider, brightness); }

float pf_brightness(void) {
    static bool looked;
    if (!looked) {
        looked = true;
        void *ds = dlopen("/System/Library/PrivateFrameworks/DisplayServices.framework/DisplayServices", RTLD_NOW);
        if (ds) {
            *(void **)&DisplayServicesGetBrightness = dlsym(ds, "DisplayServicesGetBrightness");
            *(void **)&DisplayServicesSetBrightness = dlsym(ds, "DisplayServicesSetBrightness");
        }
    }
    float value = atomic_load(&brightness_slider.wanted);
    if (value >= 0) return value;
    CGDirectDisplayID screen = built_in_screen();
    if (!screen || !DisplayServicesGetBrightness || !DisplayServicesSetBrightness) return -1;
    return DisplayServicesGetBrightness(screen, &value) == 0 ? value : -1;
}

// ---- Pressing keys ----

bool pf_may_press_keys(bool ask) {
    NSDictionary *options = @{ (__bridge NSString *)kAXTrustedCheckOptionPrompt : @(ask) };
    return AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
}

void pf_press_key(int code) {
    for (int down = 1; down >= 0; down--) {
        CGEventRef event = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)code, down);
        if (!event) return;
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
    }
}
