#import <AppKit/AppKit.h>

// The bottle cap drawn around the pointer. It turns with the real one.
typedef enum { LOOK_CAP, LOOK_SMOOTH, LOOK_RING } Look;

@interface DialView : NSView {
    Look look;
    float red, green, blue;
    float degrees, value;
    NSString *big, *label;
    void (*pressed)(void);
}
@property(nonatomic) Look look;
@property(nonatomic) float red, green, blue;
@property(nonatomic) float degrees;         // clockwise
@property(nonatomic) float value;           // 0 to 1 on the ring, or -1 for no ring
@property(nonatomic, copy) NSString *big, *label;
@property(nonatomic) void (*pressed)(void);
@end
