#pragma once
#include <stdint.h>
#include <sys/ioctl.h>
struct dk_cd_read_toc_t { uint8_t format, formatAsTime, reserved[5]; struct { uint8_t session, track; } address; uint16_t bufferLength; void *buffer; };
struct CDTOC { uint16_t length; uint8_t sessionFirst, sessionLast; };
#define DKIOCCDREADTOC 7
enum { kCDTrackInfoAddressTypeTrackNumber = 1 };
