// Newer AppKit names that GNUstep does not have yet.
#ifdef __OBJC__
#import <AppKit/AppKit.h>
#define NSLineCapStyleRound NSRoundLineCapStyle
#define NSButtonTypeSwitch NSSwitchButton
#define NSBezelStyleRounded NSRoundedBezelStyle
@interface NSApplication (Sim)
- (void)setActivationPolicy:(NSInteger)policy;
@end
@interface NSMenu (Sim)
- (void)removeAllItems;
@end
@interface NSStatusItem (Sim)
- (NSStatusItem *)button;
@end
#endif
