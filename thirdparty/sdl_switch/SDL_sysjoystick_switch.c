// Nintendo Switch joystick driver (libnx pad API): one combined pad, P1 + handheld.
// Registered through SDL's SDL_JOYSTICK_PRIVATE hook (SDL_PRIVATE_JoystickDriver).
#include "SDL_internal.h"
#include "joystick/SDL_sysjoystick.h"

#include <switch.h>

// SDL button index == libnx HidNpadButton bit index (A,B,X,Y,StickL,StickR,L,R,ZL,ZR,Plus,Minus,Left,Up,Right,Down).
#define NB_BUTTONS 16

static PadState s_pad;

static bool SWITCH_JoystickInit(void)
{
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&s_pad);
    padUpdate(&s_pad);
    SDL_PrivateJoystickAdded(1);
    return true;
}

static int SWITCH_JoystickGetCount(void) { return 1; }
static void SWITCH_JoystickDetect(void) {}
static bool SWITCH_JoystickIsDevicePresent(Uint16 vendor_id, Uint16 product_id, Uint16 version, const char *name) { return false; }
static const char *SWITCH_JoystickGetDeviceName(int device_index) { return "Nintendo Switch"; }
static const char *SWITCH_JoystickGetDevicePath(int device_index) { return NULL; }
static int SWITCH_JoystickGetDeviceSteamVirtualGamepadSlot(int device_index) { return -1; }
static int SWITCH_JoystickGetDevicePlayerIndex(int device_index) { return -1; }
static void SWITCH_JoystickSetDevicePlayerIndex(int device_index, int player_index) {}
static SDL_GUID SWITCH_JoystickGetDeviceGUID(int device_index) { return SDL_CreateJoystickGUIDForName("Nintendo Switch"); }
static SDL_JoystickID SWITCH_JoystickGetDeviceInstanceID(int device_index) { return device_index + 1; }

static bool SWITCH_JoystickOpen(SDL_Joystick *joystick, int device_index)
{
    joystick->nbuttons = NB_BUTTONS;
    joystick->naxes = 4;
    joystick->nhats = 0;
    return true;
}

static bool SWITCH_JoystickRumble(SDL_Joystick *joystick, Uint16 low, Uint16 high) { return SDL_Unsupported(); }
static bool SWITCH_JoystickRumbleTriggers(SDL_Joystick *joystick, Uint16 left, Uint16 right) { return SDL_Unsupported(); }
static bool SWITCH_JoystickSetLED(SDL_Joystick *joystick, Uint8 r, Uint8 g, Uint8 b) { return SDL_Unsupported(); }
static bool SWITCH_JoystickSendEffect(SDL_Joystick *joystick, const void *data, int size) { return SDL_Unsupported(); }
static bool SWITCH_JoystickSetSensorsEnabled(SDL_Joystick *joystick, bool enabled) { return SDL_Unsupported(); }

static void SWITCH_JoystickUpdate(SDL_Joystick *joystick)
{
    Uint64 ts = SDL_GetTicksNS();
    padUpdate(&s_pad);
    u64 held = padGetButtons(&s_pad);
    for (int i = 0; i < NB_BUTTONS; i++) {
        SDL_SendJoystickButton(ts, joystick, i, (held >> i) & 1); // SDL drops unchanged values
    }
    HidAnalogStickState l = padGetStickPos(&s_pad, 0), r = padGetStickPos(&s_pad, 1);
    // libnx: -32767..32767, +Y is up; SDL: +Y is down.
    SDL_SendJoystickAxis(ts, joystick, 0, (Sint16)l.x);
    SDL_SendJoystickAxis(ts, joystick, 1, (Sint16)-l.y);
    SDL_SendJoystickAxis(ts, joystick, 2, (Sint16)r.x);
    SDL_SendJoystickAxis(ts, joystick, 3, (Sint16)-r.y);
}

static void SWITCH_JoystickClose(SDL_Joystick *joystick) {}
static void SWITCH_JoystickQuit(void) {}

static bool SWITCH_JoystickGetGamepadMapping(int device_index, SDL_GamepadMapping *out)
{
    // By label, not position: the game's Xbox A/B/X/Y are the Switch buttons of the same letter (A accepts, B goes back).
    *out = (SDL_GamepadMapping){
        .a = { EMappingKind_Button, 0 },
        .b = { EMappingKind_Button, 1 },
        .x = { EMappingKind_Button, 2 },
        .y = { EMappingKind_Button, 3 },
        .back = { EMappingKind_Button, 11 },
        .guide = { EMappingKind_None, 255 },
        .start = { EMappingKind_Button, 10 },
        .leftstick = { EMappingKind_Button, 4 },
        .rightstick = { EMappingKind_Button, 5 },
        .leftshoulder = { EMappingKind_Button, 6 },
        .rightshoulder = { EMappingKind_Button, 7 },
        .dpup = { EMappingKind_Button, 13 },
        .dpdown = { EMappingKind_Button, 15 },
        .dpleft = { EMappingKind_Button, 12 },
        .dpright = { EMappingKind_Button, 14 },
        .misc1 = { EMappingKind_None, 255 },
        .right_paddle1 = { EMappingKind_None, 255 },
        .left_paddle1 = { EMappingKind_None, 255 },
        .right_paddle2 = { EMappingKind_None, 255 },
        .left_paddle2 = { EMappingKind_None, 255 },
        .leftx = { EMappingKind_Axis, 0 },
        .lefty = { EMappingKind_Axis, 1 },
        .rightx = { EMappingKind_Axis, 2 },
        .righty = { EMappingKind_Axis, 3 },
        .lefttrigger = { EMappingKind_Button, 8 },
        .righttrigger = { EMappingKind_Button, 9 },
    };
    return true;
}

SDL_JoystickDriver SDL_PRIVATE_JoystickDriver = {
    SWITCH_JoystickInit,
    SWITCH_JoystickGetCount,
    SWITCH_JoystickDetect,
    SWITCH_JoystickIsDevicePresent,
    SWITCH_JoystickGetDeviceName,
    SWITCH_JoystickGetDevicePath,
    SWITCH_JoystickGetDeviceSteamVirtualGamepadSlot,
    SWITCH_JoystickGetDevicePlayerIndex,
    SWITCH_JoystickSetDevicePlayerIndex,
    SWITCH_JoystickGetDeviceGUID,
    SWITCH_JoystickGetDeviceInstanceID,
    SWITCH_JoystickOpen,
    SWITCH_JoystickRumble,
    SWITCH_JoystickRumbleTriggers,
    SWITCH_JoystickSetLED,
    SWITCH_JoystickSendEffect,
    SWITCH_JoystickSetSensorsEnabled,
    SWITCH_JoystickUpdate,
    SWITCH_JoystickClose,
    SWITCH_JoystickQuit,
    SWITCH_JoystickGetGamepadMapping
};
