#include <stdafx.h>
#include "boot_screen_switch.h"
#include <res/images/game_icon_256.bmp.h>
#include <os/switch/libnx.h>

#define Mutex LibnxMutex
extern "C"
{
#include <switch/display/framebuffer.h>
}
#undef Mutex

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

static constexpr int W = 1280, H = 720;
// A pointer, not a std::thread: Start runs in userAppInit, before static constructors, which would reset an object.
static std::thread* g_thread;
static std::atomic<bool> g_stop;

// 5x7 glyphs, one row per byte (bit 4 = leftmost); only the characters the screen needs.
static constexpr char GLYPH_CHARS[] = "SELonictwhdlag.206";
static constexpr uint8_t GLYPHS[][7] = {
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}, {0x00,0x00,0x16,0x19,0x11,0x11,0x11}, {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E},
    {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E}, {0x08,0x08,0x1C,0x08,0x08,0x09,0x06}, {0x00,0x00,0x11,0x11,0x15,0x15,0x0A},
    {0x10,0x10,0x16,0x19,0x11,0x11,0x11}, {0x01,0x01,0x0D,0x13,0x11,0x11,0x0F}, {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F}, {0x00,0x0F,0x11,0x11,0x0F,0x01,0x0E}, {0x00,0x00,0x00,0x00,0x00,0x00,0x04},
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
};

static constexpr uint32_t Rgb(uint32_t r, uint32_t g, uint32_t b) { return 0xFF000000u | (b << 16) | (g << 8) | r; }

static void Rect(uint32_t* px, int stride, int x0, int y0, int x1, int y1, uint32_t c)
{
    x0 = std::max(x0, 0); x1 = std::min(x1, W); y0 = std::max(y0, 0); y1 = std::min(y1, H);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            px[y * stride + x] = c;
}

static void Text(uint32_t* px, int stride, const char* s, int cx, int y, int scale, uint32_t c)
{
    int len = (int)strlen(s), x = cx - len * 6 * scale / 2;
    for (; *s; s++, x += 6 * scale)
    {
        const char* p = strchr(GLYPH_CHARS, *s);
        if (*s == ' ' || !p)
            continue;
        const uint8_t* g = GLYPHS[p - GLYPH_CHARS];
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 5; b++)
                if (g[r] & (0x10 >> b))
                    Rect(px, stride, x + b * scale, y + r * scale, x + (b + 1) * scale, y + (r + 1) * scale, c);
    }
}

// Ring seen edge-on to face-on: horizontal radius follows |cos|.
static void Ring(uint32_t* px, int stride, int cx, int cy, int r, float angle)
{
    float k = std::fabs(std::cos(angle));
    float rx = std::max(r * k, 3.0f), thick = std::max(r * 0.22f, 3.0f), ri = r - thick;
    uint32_t c = Rgb(255, (uint32_t)(190 + 50 * k), (uint32_t)(40 + 60 * k));
    for (int y = -r; y <= r; y++)
    {
        float t = (float)y / r;
        int xo = (int)(rx * std::sqrt(std::max(0.0f, 1 - t * t))), xi = 0;
        if (std::abs(y) < ri)
            xi = (int)(std::max(rx - thick, 0.0f) * std::sqrt(std::max(0.0f, 1 - (y / ri) * (y / ri))));
        Rect(px, stride, cx - xo, cy + y, cx - xi, cy + y + 1, c);
        Rect(px, stride, cx + xi, cy + y, cx + xo, cy + y + 1, c);
    }
}

// The game icon (MarathonRecompResources/images/game_icon_256.bmp): 24-bit BMP, rows bottom-up, BGR, 54-byte header.
static constexpr int IconSize = 256;
static void Icon(uint32_t* px, int stride, int x0, int y0)
{
    if (sizeof(g_game_icon_256) < 54 + IconSize * IconSize * 3)
        return;
    const uint8_t* bits = g_game_icon_256 + 54;
    for (int y = 0; y < IconSize; y++)
    {
        if (y0 + y < 0 || y0 + y >= H)
            continue;
        const uint8_t* row = bits + (IconSize - 1 - y) * IconSize * 3;
        uint32_t* out = px + (y0 + y) * stride + x0;
        for (int x = 0; x < IconSize; x++)
            out[x] = Rgb(row[x * 3 + 2], row[x * 3 + 1], row[x * 3]);
    }
}

static void Frame(uint32_t* px, int stride, float t)
{
    for (int y = 0; y < H; y++)
        std::fill_n(px + y * stride, W, Rgb(8 + y * 20 / H, 20 + y * 60 / H, 90 + y * 120 / H));

    for (int i = 0; i < 16; i++) // speed lines, right to left
    {
        float speed = 900 + (i * 137 % 600), len = 120 + (i * 53 % 260);
        int x = W - (int)std::fmod(t * speed + i * 211, W + len);
        int y = 20 + (i * 97) % (H - 40);
        Rect(px, stride, x, y, x + (int)len, y + 2 + i % 3, i % 3 ? Rgb(255, 255, 255) : Rgb(120, 230, 255));
    }

    // Rings orbit the game icon on a tilted ellipse: the far half is drawn behind it, the near half in front.
    constexpr int RingCount = 6, IconCx = W / 2, IconCy = 270;
    auto rings = [&](bool front)
    {
        for (int i = 0; i < RingCount; i++)
        {
            float a = t * 1.4f + i * 6.2831853f / RingCount;
            if ((std::sin(a) > 0) != front)
                continue;
            int r = (int)(30 + 8 * std::sin(a)); // nearer rings look bigger
            Ring(px, stride, IconCx + (int)(250 * std::cos(a)), IconCy + (int)(70 * std::sin(a)), r, t * 5 + i);
        }
    };
    rings(false);
    Icon(px, stride, IconCx - IconSize / 2, IconCy - IconSize / 2 + (int)(8 * std::sin(t * 3)));
    rings(true);

    Text(px, stride, "Sonic 2006 Switch Edition", W / 2 + 4, 474, 6, Rgb(0, 20, 60));
    Text(px, stride, "Sonic 2006 Switch Edition", W / 2, 470, 6, Rgb(255, 255, 255));
    char loading[16] = "Loading";
    strncat(loading, "...", (size_t)(t * 2) % 4);
    Text(px, stride, loading, W / 2, 590, 4, Rgb(120, 230, 255));
}

static void Run()
{
    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb, nwindowGetDefault(), W, H, PIXEL_FORMAT_RGBA_8888, 2)))
        return;
    framebufferMakeLinear(&fb);

    auto start = std::chrono::steady_clock::now();
    while (!g_stop)
    {
        u32 stride = 0;
        uint32_t* px = (uint32_t*)framebufferBegin(&fb, &stride);
        Frame(px, stride / 4, std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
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
