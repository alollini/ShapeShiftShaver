#pragma once
#include <CoreFoundation/CFString.h>
typedef const struct __CFAllocator *CFAllocatorRef; typedef struct __CFRunLoop *CFRunLoopRef; typedef struct __CFRunLoopSource *CFRunLoopSourceRef; typedef struct __CFDictionary *CFMutableDictionaryRef; typedef const struct __CFNumber *CFNumberRef; typedef const struct __CFBoolean *CFBooleanRef; typedef CFStringRef CFRunLoopMode;
struct CFRunLoopSourceContext { CFIndex version; void *info; const void *(*retain)(const void *); void (*release)(const void *); CFStringRef (*copyDescription)(const void *); Boolean (*equal)(const void *, const void *); unsigned long (*hash)(const void *); void (*schedule)(void *, CFRunLoopRef, CFRunLoopMode); void (*cancel)(void *, CFRunLoopRef, CFRunLoopMode); void (*perform)(void *); };
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define CFSTR(x) ((CFStringRef)(x))
enum { kCFStringEncodingASCII = 0x600, kCFNumberSInt32Type = 3 };
extern "C" { extern CFAllocatorRef kCFAllocatorDefault; extern CFBooleanRef kCFBooleanTrue; extern CFStringRef kCFRunLoopDefaultMode;
Boolean CFRunLoopIsWaiting(CFRunLoopRef); void CFRunLoopStop(CFRunLoopRef); CFRunLoopRef CFRunLoopGetCurrent(void); void CFRunLoopRun(void); void CFRunLoopAddSource(CFRunLoopRef, CFRunLoopSourceRef, CFStringRef); CFRunLoopSourceRef CFRunLoopSourceCreate(CFAllocatorRef, CFIndex, CFRunLoopSourceContext *);
CFTypeRef CFRetain(CFTypeRef); void CFDictionarySetValue(CFMutableDictionaryRef, const void *, const void *); Boolean CFNumberGetValue(CFNumberRef, CFIndex, void *); }
