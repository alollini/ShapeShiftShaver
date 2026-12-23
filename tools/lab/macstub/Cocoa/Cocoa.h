// The names of Apple's Cocoa that utils_macosx.mm uses, declared by hand (r79):
// see macstubs.sh. A name or a type that differs from Apple's is not found.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil nullptr
#define _Nonnull
typedef double CGFloat;
typedef unsigned long NSUInteger; typedef long NSInteger;
typedef struct { CGFloat x, y; } NSPoint; typedef struct { CGFloat width, height; } NSSize;
typedef struct { NSPoint origin; NSSize size; } NSRect;
extern "C" { CGFloat NSMinX(NSRect), NSMaxX(NSRect), NSMidX(NSRect), NSMinY(NSRect), NSMaxY(NSRect), NSWidth(NSRect), NSHeight(NSRect); BOOL NSPointInRect(NSPoint, NSRect); }
typedef struct { unsigned long state; id *itemsPtr; unsigned long *mutationsPtr; unsigned long extra[5]; } NSFastEnumerationState;
@class NSString, NSArray, NSMenu, NSWindow, NSView, NSCursor;
__attribute__((objc_root_class)) @interface NSObject
+ (id)alloc; - (id)init; - (id)retain; - (void)release; + (Class)class; - (Class)class; - (BOOL)isKindOfClass:(Class)c;
- (BOOL)respondsToSelector:(SEL)s; + (BOOL)respondsToSelector:(SEL)s; - (id)autorelease;
@end
extern "C" NSString *NSStringFromClass(Class);
@interface NSString : NSObject
- (const char *)UTF8String; - (BOOL)hasPrefix:(NSString *)s; - (BOOL)isEqualToString:(NSString *)s; - (NSString *)stringByDeletingLastPathComponent;
@end
@interface NSConstantString : NSString { char *c; unsigned int n; } @end
extern "C" int __CFConstantStringClassReference[];
@interface NSArray : NSObject
- (NSUInteger)count; - (id)objectAtIndex:(NSUInteger)i;
- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)s objects:(id *)o count:(NSUInteger)n;
@end
@interface NSResponder : NSObject
- (NSResponder *)nextResponder; - (void)setNextResponder:(NSResponder *)r;
@end
@interface NSView : NSResponder
- (NSRect)bounds; - (NSPoint)convertPoint:(NSPoint)p fromView:(NSView *)v;
@end
typedef NSUInteger NSWindowStyleMask;
enum { NSWindowStyleMaskFullScreen = 1 << 14, NSWindowStyleMaskResizable = 8, NSWindowOcclusionStateVisible = 2 };
@protocol NSWindowDelegate @end
@interface NSWindow : NSResponder
- (NSWindowStyleMask)styleMask; - (void)setStyleMask:(NSWindowStyleMask)m; - (NSRect)frame; - (NSView *)contentView; - (id<NSWindowDelegate>)delegate;
- (NSResponder *)firstResponder; - (BOOL)makeFirstResponder:(NSResponder *)r; - (BOOL)isKeyWindow; - (BOOL)isVisible;
- (BOOL)ignoresMouseEvents; - (void)setIgnoresMouseEvents:(BOOL)b; - (NSPoint)mouseLocationOutsideOfEventStream; - (NSInteger)windowNumber;
- (NSUInteger)occlusionState; - (void)invalidateCursorRectsForView:(NSView *)v;
+ (NSInteger)windowNumberAtPoint:(NSPoint)p belowWindowWithWindowNumber:(NSInteger)n;
@end
@interface NSPanel : NSWindow @end
@interface NSCursor : NSObject
+ (NSCursor *)currentCursor; - (void)set;
@end
@interface NSMenuItem : NSObject
@property BOOL hasSubmenu; @property NSMenu *submenu; @property(copy) NSString *keyEquivalent, *title; @property NSUInteger keyEquivalentModifierMask;
- (void)setTarget:(id)t; - (void)setAction:(SEL)a;
@end
@interface NSMenu : NSObject
@property NSArray *itemArray; - (void)removeItem:(NSMenuItem *)i; + (void)setMenuBarVisible:(BOOL)b;
@end
@interface NSApplication : NSObject
- (NSMenu *)mainMenu; - (NSArray *)windows; - (BOOL)isActive;
@end
extern NSApplication *NSApp;
typedef NSUInteger NSEventModifierFlags;
enum { NSEventModifierFlagShift = 1 << 17, NSEventModifierFlagControl = 1 << 18, NSEventModifierFlagOption = 1 << 19, NSEventModifierFlagCommand = 1 << 20 };
@interface NSEvent : NSObject
+ (NSPoint)mouseLocation; + (NSUInteger)pressedMouseButtons; + (NSEventModifierFlags)modifierFlags;
@end
@interface NSBundle : NSObject + (NSBundle *)mainBundle; - (NSString *)bundlePath; @end
@interface NSUserDefaults : NSObject
+ (NSUserDefaults *)standardUserDefaults; - (void)setObject:(id)o forKey:(NSString *)k; - (NSString *)stringForKey:(NSString *)k; - (BOOL)synchronize;
@end
@interface NSFileManager : NSObject + (NSFileManager *)defaultManager; - (BOOL)fileExistsAtPath:(NSString *)p isDirectory:(BOOL *)d; @end
@interface NSAutoreleasePool : NSObject @end
enum { NSActivityUserInitiatedAllowingIdleSystemSleep = 1 };
@interface NSProcessInfo : NSObject + (NSProcessInfo *)processInfo; - (id)beginActivityWithOptions:(uint64_t)o reason:(NSString *)r; @end
