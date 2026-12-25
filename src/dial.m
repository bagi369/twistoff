#import "dial.h"
#include <math.h>

#include "knob.h"

@implementation DialView
@synthesize look, red, green, blue, degrees, value, big, label, pressed;

- (void)mouseDown:(NSEvent *)event { (void)event; if (pressed) pressed(); }
// Two feet pressed down count as a two-finger click.
- (void)rightMouseDown:(NSEvent *)event { (void)event; if (pressed) pressed(); }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { (void)event; return YES; }

static NSBezierPath *disc(CGFloat r) {
    return [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(-r, -r, 2 * r, 2 * r)];
}

// An arc of the ring around the cap, from 0 at lower left to 1 at lower right.
static void stroke_ring(CGFloat r, CGFloat upto) {
    NSBezierPath *p = [NSBezierPath bezierPath];
    [p appendBezierPathWithArcWithCenter:NSZeroPoint radius:r startAngle:225 endAngle:225 - 270 * upto clockwise:YES];
    [p setLineWidth:6];
    [p setLineCapStyle:NSLineCapStyleRound];
    [p stroke];
}

static void draw_centered(NSString *text, NSFont *font, CGFloat y, CGFloat white, CGFloat alpha) {
    if (![text length]) return;
    NSDictionary *style = @{ NSFontAttributeName : font,
                             NSForegroundColorAttributeName : [NSColor colorWithCalibratedWhite:white alpha:alpha] };
    NSSize size = [text sizeWithAttributes:style];
    [text drawAtPoint:NSMakePoint(-size.width / 2, y - size.height / 2) withAttributes:style];
}

- (NSColor *)shade:(CGFloat)s {
    return [NSColor colorWithCalibratedRed:red * s green:green * s blue:blue * s alpha:1];
}

- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    NSRect b = [self bounds];
    CGFloat R = MIN(b.size.width, b.size.height) / 2;
    NSAffineTransform *center = [NSAffineTransform transform];
    [center translateXBy:NSMidX(b) yBy:NSMidY(b)];
    [center scaleBy:R / 120];
    [center concat];

    [[NSColor colorWithCalibratedRed:0.07 green:0.07 blue:0.08 alpha:0.88] set];
    [disc(119) fill];
    if (value >= 0) {
        [[NSColor colorWithCalibratedWhite:1 alpha:0.18] set];
        stroke_ring(108, 1);
        if (value > 0) {
            if (look == LOOK_RING) [[self shade:1] set]; else [[NSColor whiteColor] set];
            stroke_ring(108, MIN(value, 1));
        }
    }

    // Dark letters on a light cap. The plain ring has the dark background.
    CGFloat ink = look != LOOK_RING && 0.3 * red + 0.59 * green + 0.11 * blue > 0.62 ? 0.1 : 1;

    [NSGraphicsContext saveGraphicsState];
    NSAffineTransform *turn = [NSAffineTransform transform];
    [turn rotateByDegrees:-degrees];
    [turn concat];
    if (look == LOOK_CAP) {
        NSBezierPath *crown = [NSBezierPath bezierPath];
        int points = KNOB_CLICKS_PER_TURN * 16;
        for (int i = 0; i < points; i++) {
            double a = 2 * M_PI * i / points, r = 90 + 5 * cos(KNOB_CLICKS_PER_TURN * a);
            NSPoint p = NSMakePoint(r * sin(a), r * cos(a));
            if (i) [crown lineToPoint:p]; else [crown moveToPoint:p];
        }
        [crown closePath];
        [[self shade:0.72] set];
        [crown fill];
    }
    if (look != LOOK_RING) {
        [[self shade:1] set];
        [disc(look == LOOK_CAP ? 76 : 92) fill];
    }
    NSBezierPath *mark = [NSBezierPath bezierPath];
    [mark moveToPoint:NSMakePoint(0, 58)];
    [mark lineToPoint:NSMakePoint(0, 69)];
    [mark setLineWidth:6];
    [mark setLineCapStyle:NSLineCapStyleRound];
    [[NSColor colorWithCalibratedWhite:ink alpha:1] set];
    if (look != LOOK_RING || value < 0) [mark stroke];
    [NSGraphicsContext restoreGraphicsState];

    draw_centered(big, [NSFont boldSystemFontOfSize:[big length] > 4 ? 26 : 46], 6, ink, 1);
    draw_centered(label, [NSFont systemFontOfSize:13], -28, ink, 0.9);
}

@end
