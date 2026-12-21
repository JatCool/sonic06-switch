#pragma once

// Animated boot screen on libnx's software framebuffer; it must be stopped before the deko3d swap chain binds the window.
void SwitchBootScreenStart();
// Blocks until the thread has exited and the framebuffer is closed. Safe to call repeatedly / without Start.
void SwitchBootScreenStop();
