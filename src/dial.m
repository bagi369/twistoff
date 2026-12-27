#import "dial.h"
#include <math.h>

#include "knob.h"

@implementation DialView
@synthesize look, ring, back, red, green, blue, degrees, value, big, label, pressed;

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

// The same arc as separate dots.
static void draw_dots(CGFloat r, CGFloat upto) {
    enum { DOTS = 28 };
    for (int i = 0; i < DOTS && i < upto * DOTS; i++) {
        double a = (225 - 270.0 * i / (DOTS - 1)) * M_PI / 180;
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(r * cos(a) - 4, r * sin(a) - 4, 8, 8)] fill];
    }
}

- (NSColor *)ringColor {
    bool colored = ring == RING_DIAL || (ring == RING_AUTO && (look == LOOK_RING || look == LOOK_DOTS));
    if (ring == RING_HEAT) return [NSColor colorWithCalibratedHue:0.36 * (1 - MIN(value, 1)) saturation:0.8 brightness:0.9 alpha:1];
    if (colored) return [self shade:1];
    return [NSColor colorWithCalibratedWhite:back == BACK_LIGHT ? 0.15 : 1 alpha:1];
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

    bool capped = look != LOOK_RING && look != LOOK_DOTS;  // is there something in the middle?
    if (back == BACK_DARK) [[NSColor colorWithCalibratedRed:0.07 green:0.07 blue:0.08 alpha:0.88] set];
    else [[NSColor colorWithCalibratedWhite:0.96 alpha:0.92] set];
    if (back != BACK_NONE) {
        [disc(119) fill];
    } else {  // a shadow keeps it readable on anything
        NSShadow *shadow = [[NSShadow alloc] init];
        [shadow setShadowColor:[NSColor colorWithCalibratedWhite:0 alpha:0.8]];
        [shadow setShadowBlurRadius:5];
        [shadow setShadowOffset:NSZeroSize];
        [shadow set];
    }
    if (value >= 0) {
        void (*draw)(CGFloat, CGFloat) = look == LOOK_DOTS ? draw_dots : stroke_ring;
        [[NSColor colorWithCalibratedWhite:back == BACK_LIGHT ? 0 : 1 alpha:0.18] set];
        draw(108, 1);
        if (value > 0) {
            [[self ringColor] set];
            draw(108, MIN(value, 1));
        }
    }

    // Dark letters on a light cap, or on a light background if there is no cap.
    bool light = capped ? 0.3 * red + 0.59 * green + 0.11 * blue > 0.62 : back == BACK_LIGHT;
    CGFloat ink = light ? 0.1 : 1;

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
    if (look == LOOK_VINYL) {
        [[NSColor colorWithCalibratedWhite:0.06 alpha:1] set];
        [disc(94) fill];
        [[NSColor colorWithCalibratedWhite:1 alpha:0.12] set];
        for (int r = 60; r < 94; r += 5) [disc(r) stroke];
    }
    if (capped) {
        [[self shade:1] set];
        [disc(look == LOOK_CAP ? 76 : look == LOOK_VINYL ? 54 : 92) fill];
    }
    NSBezierPath *mark = [NSBezierPath bezierPath];
    [mark moveToPoint:NSMakePoint(0, 58)];
    [mark lineToPoint:NSMakePoint(0, 69)];
    [mark setLineWidth:6];
    [mark setLineCapStyle:NSLineCapStyleRound];
    [[NSColor colorWithCalibratedWhite:look == LOOK_VINYL ? 1 : ink alpha:1] set];
    if (capped || value < 0) [mark stroke];
    [NSGraphicsContext restoreGraphicsState];

    draw_centered(big, [NSFont boldSystemFontOfSize:[big length] > 4 ? 26 : 46], 6, ink, 1);
    draw_centered(label, [NSFont systemFontOfSize:13], -28, ink, 0.9);
}

@end
