#pragma once
@protocol MTLDevice - (void)release; @end
extern "C" id<MTLDevice> MTLCreateSystemDefaultDevice(void);
