#include <stdafx.h>
#include "boot_screen_switch.h"
#include "boot_screen_draw.h"
#include <decompressor.h>
#include <res/images/boot_screen.bin.h>
#include <os/switch/libnx.h>

#define Mutex LibnxMutex
extern "C"
{
#include <switch/display/framebuffer.h>
}
#undef Mutex

#include <atomic>
#include <chrono>
#include <thread>

// A pointer, not a std::thread: Start runs in userAppInit, before static constructors, which would reset an object.
static std::thread* g_thread;
static std::atomic<bool> g_stop;

// The configuration is not loaded yet.
static bool IsUkrainian()
{
    char line[256];
    bool result = false;

    if (FILE* file = fopen("sdmc:/switch/MarathonRecomp/config.toml", "r"))
    {
        while (!result && fgets(line, sizeof(line), file))
            result = strncmp(line, "Language", 8) == 0 && strstr(line, "\"Ukrainian\"") != nullptr;

        fclose(file);
    }

    return result;
}

static void Run()
{
    assert(g_boot_screen_uncompressed_size == BootScreenPicture::DATA_SIZE);
    const BootScreenPicture picture(decompressZstd(g_boot_screen, g_boot_screen_uncompressed_size).get(), IsUkrainian());

    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb, nwindowGetDefault(), picture.W, picture.H, PIXEL_FORMAT_RGBA_8888, 2)))
        return;
    framebufferMakeLinear(&fb);

    auto start = std::chrono::steady_clock::now();
    while (!g_stop)
    {
        u32 stride = 0;
        uint32_t* px = (uint32_t*)framebufferBegin(&fb, &stride);
        picture.Draw(px, stride / 4, std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
        framebufferEnd(&fb);
        std::this_thread::sleep_for(std::chrono::milliseconds(16)); // vsync in End makes this ~30 fps
    }
    framebufferClose(&fb);
}

void SwitchBootScreenStart()
{
    g_thread = new std::thread(Run);
}

void SwitchBootScreenStop()
{
    g_stop = true;
    if (g_thread != nullptr && g_thread->joinable())
        g_thread->join();
}
