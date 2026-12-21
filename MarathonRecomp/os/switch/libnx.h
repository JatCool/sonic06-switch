#pragma once

// Pull in only the libnx headers we need: <switch.h> drags in names that clash with the project's (e.g. Mutex).
// libnx's sub-headers have no extern "C" of their own (only <switch.h> adds it).
#define Mutex LibnxMutex
extern "C"
{
#include <switch/types.h>
#include <switch/arm/counter.h>
#include <switch/kernel/svc.h>
#include <switch/kernel/virtmem.h>
#include <switch/kernel/thread.h>
#include <switch/runtime/env.h>
#include <switch/runtime/hosversion.h>
#include <switch/services/set.h>
#include <switch/services/audout.h>
#include <switch/display/native_window.h>
#include <switch/services/applet.h>
#include <switch/services/clkrst.h>
#include <switch/services/hid.h>
#include <switch/runtime/pad.h>
#include <switch/runtime/devices/console.h>
#include <switch/nvidia/gpu_channel.h>
}
#undef Mutex
