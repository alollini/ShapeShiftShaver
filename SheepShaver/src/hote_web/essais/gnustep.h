/* gnustep.h - hw_mac.m sans Mac : le peu de Foundation que GNUstep 1.31 n'a pas.
 * SPDX-License-Identifier: MIT
 * Pris par « essai.sh gnustep » (-include), jamais par un émulateur. */
#ifdef __OBJC__
#import <Foundation/Foundation.h>
#define NSURLErrorAppTransportSecurityRequiresSecureConnection (-1022)
typedef struct { NSInteger majorVersion, minorVersion, patchVersion; } NSOperatingSystemVersion;
@interface NSProcessInfo (HwEssai)
- (NSOperatingSystemVersion)operatingSystemVersion;
@end
@implementation NSProcessInfo (HwEssai)
- (NSOperatingSystemVersion)operatingSystemVersion { NSOperatingSystemVersion v = { 0, 0, 0 }; return v; }
@end
@interface NSData (HwEssai)
- (void)enumerateByteRangesUsingBlock:(void (^)(const void *, NSRange, BOOL *))b;
@end
@implementation NSData (HwEssai)
- (void)enumerateByteRangesUsingBlock:(void (^)(const void *, NSRange, BOOL *))b { BOOL s = NO; b([self bytes], NSMakeRange(0, [self length]), &s); }
@end
#endif
