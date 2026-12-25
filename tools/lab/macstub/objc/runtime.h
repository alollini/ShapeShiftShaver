#pragma once
#ifndef __OBJC__
typedef struct objc_class *Class; typedef struct objc_object { Class isa; } *id;
#endif
typedef struct objc_selector *SEL;
extern "C" { Class objc_getClass(const char *); SEL sel_registerName(const char *); }
