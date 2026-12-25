#pragma once
extern "C" void objc_msgSend(void);
#ifdef __x86_64__
extern "C" void objc_msgSend_stret(void);
#endif
