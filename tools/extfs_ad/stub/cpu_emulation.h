// Test build: "Mac memory" is a host buffer, addresses are offsets in it
#ifndef CPU_EMULATION_H
#define CPU_EMULATION_H
extern uint8 test_mem[65536];
static inline uint8 *Mac2HostAddr(uint32 a) { return test_mem + a; }
static inline uint32 Host2MacAddr(uint8 *p) { return (uint32)(p - test_mem); }
static inline uint32 ReadMacInt32(uint32 a) { uint8 *p = test_mem + a; return (uint32(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static inline uint32 ReadMacInt16(uint32 a) { uint8 *p = test_mem + a; return (p[0] << 8) | p[1]; }
static inline uint32 ReadMacInt8(uint32 a) { return test_mem[a]; }
static inline void WriteMacInt32(uint32 a, uint32 v) { uint8 *p = test_mem + a; p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static inline void WriteMacInt16(uint32 a, uint32 v) { uint8 *p = test_mem + a; p[0] = v >> 8; p[1] = v; }
static inline void WriteMacInt8(uint32 a, uint32 v) { test_mem[a] = v; }
static inline void Mac_memset(uint32 a, int c, size_t n) { memset(test_mem + a, c, n); }
static inline void *Mac2Host_memcpy(void *d, uint32 s, size_t n) { return memcpy(d, test_mem + s, n); }
static inline void *Host2Mac_memcpy(uint32 d, const void *s, size_t n) { return memcpy(test_mem + d, s, n); }
static inline void Mac2Mac_memcpy(uint32 d, uint32 s, size_t n) { memmove(test_mem + d, test_mem + s, n); }
#endif
