#pragma once
extern "C" { void mach_error(const char *, int); }
extern "C" char *mach_error_string(int);
