#import <AppKit/AppKit.h>

// The bottle cap drawn around the pointer. It turns with the real one.
typedef enum { LOOK_CAP, LOOK_SMOOTH, LOOK_RING, LOOK_VINYL, LOOK_DOTS } Look;
typedef enum { RING_AUTO, RING_PLAIN, RING_DIAL, RING_HEAT } Ring;
typedef enum { BACK_DARK, BACK_LIGHT, BACK_NONE } Back;

@interface DialView : NSView {
    Look look;
    Ring ring;
    Back back;
    float red, green, blue;
    float degrees, value;
    NSString *big, *label;
    void (*pressed)(void);
}
@property(nonatomic) Look look;
@property(nonatomic) Ring ring;             // its colour
@property(nonatomic) Back back;
@property(nonatomic) float red, green, blue;
@property(nonatomic) float degrees;         // clockwise
@property(nonatomic) float value;           // 0 to 1 on the ring, or -1 for no ring
@property(nonatomic, copy) NSString *big, *label;
@property(nonatomic) void (*pressed)(void);
@end
