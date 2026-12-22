#pragma once
#include <mach/mach.h>
#include <CoreFoundation/CoreFoundation.h>
typedef mach_port_t io_object_t, io_iterator_t, io_registry_entry_t, io_service_t; typedef struct IONotificationPort *IONotificationPortRef; typedef void (*IOServiceMatchingCallback)(void *, io_iterator_t); typedef unsigned IOOptionBits;
extern "C" { extern const mach_port_t kIOMasterPortDefault; extern mach_port_t bootstrap_port; kern_return_t IOMasterPort(mach_port_t, mach_port_t *); CFMutableDictionaryRef IOServiceMatching(const char *); CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t, CFStringRef, CFAllocatorRef, IOOptionBits); io_object_t IOIteratorNext(io_iterator_t); kern_return_t IOObjectRelease(io_object_t); IONotificationPortRef IONotificationPortCreate(mach_port_t); CFRunLoopSourceRef IONotificationPortGetRunLoopSource(IONotificationPortRef); kern_return_t IOServiceAddMatchingNotification(IONotificationPortRef, const char *, CFMutableDictionaryRef, IOServiceMatchingCallback, void *, io_iterator_t *); kern_return_t IOServiceGetMatchingServices(mach_port_t, CFMutableDictionaryRef, io_iterator_t *); }
#define kIOMatchedNotification "a"
#define kIOTerminatedNotification "b"
