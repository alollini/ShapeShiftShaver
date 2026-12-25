#pragma once
/* Apple's CFBase.h brings MacTypes.h: Point, Rect, noErr, ProcPtr... against our macos_util.h (r80; macreal.sh has the real one) */
#if __has_include(<MacTypes.h>)
#include <MacTypes.h>
#endif
typedef unsigned int CFStringEncoding; typedef const struct __CFString *CFStringRef; typedef const void *CFTypeRef; typedef long CFIndex; typedef unsigned char Boolean;
enum { kCFStringEncodingMacRoman = 0, kCFStringEncodingUTF8 = 0x08000100 };
extern "C" { CFStringRef CFStringCreateWithCString(const void *, const char *, CFStringEncoding); Boolean CFStringGetCString(CFStringRef, char *, CFIndex, CFStringEncoding); void CFRelease(CFTypeRef); }
