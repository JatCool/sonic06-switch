// Switch video driver: a window-less dummy that pumps libnx applet messages.
// SDL registers it through SDL_VIDEO_DRIVER_PRIVATE (PRIVATE_bootstrap); rendering is done by deko3d on nwindowGetDefault().
#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_PRIVATE

#include <switch.h>

#include "video/SDL_sysvideo.h"
#include "events/SDL_events_c.h"
#include "events/SDL_keyboard_c.h"

static SDL_Window *s_window;
static AppletHookCookie s_cookie;
static bool s_hooked;

static void SWITCH_GetSize(int *w, int *h)
{
    const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
    *w = docked ? 1920 : 1280;
    *h = docked ? 1080 : 720;
}

// Called from appletMainLoop() on the thread that pumps events.
static void SWITCH_AppletHook(AppletHookType type, void *param)
{
    (void)param;
    if (!s_window) {
        return;
    }
    if (type == AppletHookType_OnFocusState) {
        const bool focused = appletGetFocusState() == AppletFocusState_InFocus;
        SDL_SetKeyboardFocus(focused ? s_window : NULL); // sends WINDOW_FOCUS_GAINED/LOST
        if (focused) {
            SDL_OnApplicationDidEnterForeground();
        } else {
            SDL_OnApplicationDidEnterBackground();
        }
    } else if (type == AppletHookType_OnOperationMode) {
        int w, h;
        SWITCH_GetSize(&w, &h);
        SDL_SendWindowEvent(s_window, SDL_EVENT_WINDOW_RESIZED, w, h);
    }
}

static void SWITCH_PumpEvents(SDL_VideoDevice *_this)
{
    if (!appletMainLoop()) { // exit requested (HOME menu close)
        SDL_SendQuit();
    }
}

static bool SWITCH_CreateWindow(SDL_VideoDevice *_this, SDL_Window *window, SDL_PropertiesID create_props)
{
    s_window = window;
    if (appletGetFocusState() == AppletFocusState_InFocus) {
        SDL_SetKeyboardFocus(window);
    }
    return true;
}

static void SWITCH_DestroyWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    if (s_window == window) {
        s_window = NULL;
    }
}

static void SWITCH_SetWindowSize(SDL_VideoDevice *_this, SDL_Window *window)
{
    SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_RESIZED, window->pending.w, window->pending.h);
}

static void SWITCH_RaiseWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    if (appletGetFocusState() == AppletFocusState_InFocus) {
        SDL_SetKeyboardFocus(window);
    }
}

static bool SWITCH_VideoInit(SDL_VideoDevice *_this)
{
    SDL_DisplayMode mode;
    SDL_zero(mode);
    mode.format = SDL_PIXELFORMAT_XRGB8888;
    SWITCH_GetSize(&mode.w, &mode.h);
    mode.refresh_rate = 60.0f;
    if (SDL_AddBasicVideoDisplay(&mode) == 0) {
        return false;
    }
    appletHook(&s_cookie, SWITCH_AppletHook, NULL);
    s_hooked = true;
    return true;
}

static void SWITCH_VideoQuit(SDL_VideoDevice *_this)
{
    if (s_hooked) {
        appletUnhook(&s_cookie);
        s_hooked = false;
    }
    s_window = NULL;
}

static void SWITCH_DeleteDevice(SDL_VideoDevice *device)
{
    SDL_free(device);
}

static SDL_VideoDevice *SWITCH_CreateDevice(void)
{
    SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(SDL_VideoDevice));
    if (!device) {
        return NULL;
    }
    device->VideoInit = SWITCH_VideoInit;
    device->VideoQuit = SWITCH_VideoQuit;
    device->PumpEvents = SWITCH_PumpEvents;
    device->CreateSDLWindow = SWITCH_CreateWindow;
    device->DestroyWindow = SWITCH_DestroyWindow;
    device->SetWindowSize = SWITCH_SetWindowSize;
    device->RaiseWindow = SWITCH_RaiseWindow;
    device->free = SWITCH_DeleteDevice;
    return device;
}

VideoBootStrap PRIVATE_bootstrap = {
    "switch", "Nintendo Switch (libnx applet) video driver",
    SWITCH_CreateDevice,
    NULL,
    false
};

#endif
