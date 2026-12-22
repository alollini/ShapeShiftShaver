// Test build
#ifndef MAIN_H
#define MAIN_H
struct M68kRegisters { uint32 d[8]; uint32 a[8]; uint16 sr; };
extern void ErrorAlert(const char *text), WarningAlert(const char *text);
#endif
