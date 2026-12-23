// Redraws the labels baked into the game's textures in Ukrainian.
//   g++ -std=c++20 -O2 -static -I../../thirdparty/imgui -I../../thirdparty/stb texgen.cpp -o texgen
//   texgen <Rubik-Bold.ttf> <folder with win32/sprite> <work folder>
// Writes <work>/old and <work>/new for tools/bc_diff, which makes uk_textures.bin. The work folder holds game
// textures: keep it outside the repository. Positions were measured on the English labels.
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <imstb_truetype.h>
#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

static void Fail(const std::string& what) { fprintf(stderr, "error: %s\n", what.c_str()); exit(1); }

static Bytes ReadFile(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) Fail("cannot open " + path.string());
    return Bytes(std::istreambuf_iterator<char>(file), {});
}

struct Color { float r, g, b; };
static Color Mix(Color a, Color b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
struct Pixel { float r, g, b, a; };

// ---- DDS: DXT1, DXT5 and B8G8R8A8, straight alpha ----
struct Texture
{
    Bytes data;
    int width, height, mips, blockBytes; // blockBytes 0: B8G8R8A8

    explicit Texture(Bytes bytes) : data(std::move(bytes))
    {
        auto word = [&](int at) { uint32_t v; memcpy(&v, &data[at], 4); return v; };
        if (data.size() < 128 || memcmp(data.data(), "DDS ", 4)) Fail("not a DDS");
        height = word(12); width = word(16); mips = std::max(1u, word(28));
        if (!memcmp(&data[84], "DXT5", 4)) blockBytes = 16;
        else if (!memcmp(&data[84], "DXT1", 4)) blockBytes = 8;
        else if (word(88) == 32 && word(92) == 0xFF0000 && word(104) == 0xFF000000) blockBytes = 0;
        else Fail("unknown DDS format");
    }

    std::vector<Pixel> Decode() const
    {
        std::vector<Pixel> out(width * height);
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
            {
                Pixel& p = out[y * width + x];
                if (!blockBytes)
                {
                    const uint8_t* s = &data[128 + (y * width + x) * 4];
                    p = { float(s[2]), float(s[1]), float(s[0]), float(s[3]) };
                    continue;
                }
                const uint8_t* s = &data[128 + (y / 4 * ((width + 3) / 4) + x / 4) * blockBytes];
                const int i = (y & 3) * 4 + (x & 3);
                p.a = 255;
                if (blockBytes == 16)
                {
                    uint64_t bits = 0;
                    memcpy(&bits, s + 2, 6);
                    const int code = bits >> (3 * i) & 7, a = s[0], b = s[1];
                    p.a = code == 0 ? a : code == 1 ? b : a > b ? ((8 - code) * a + (code - 1) * b) / 7.0f
                        : code == 6 ? 0 : code == 7 ? 255 : ((6 - code) * a + (code - 1) * b) / 5.0f;
                    s += 8;
                }
                const int c0 = s[0] | s[1] << 8, c1 = s[2] | s[3] << 8, code = s[4 + (i >> 2)] >> (2 * (i & 3)) & 3;
                auto expand = [](int c) { return Color{ (c >> 11) * 255 / 31.0f, (c >> 5 & 63) * 255 / 63.0f, (c & 31) * 255 / 31.0f }; };
                const Color e0 = expand(c0), e1 = expand(c1);
                const bool four = blockBytes == 16 || c0 > c1;
                Color c = code == 0 ? e0 : code == 1 ? e1 : four ? Mix(e0, e1, (code - 1) / 3.0f) : code == 2 ? Mix(e0, e1, .5f) : Color{};
                if (!four && code == 3) p.a = 0;
                p.r = c.r; p.g = c.g; p.b = c.b;
            }
        return out;
    }

    // Only blocks with a changed pixel are encoded again, so the patch holds as little of the picture as possible.
    void Encode(std::vector<Pixel> image, std::vector<uint8_t> changed)
    {
        size_t offset = 128;
        int w = width, h = height;
        for (int mip = 0; mip < mips; mip++)
        {
            auto byte = [](float v) { return uint8_t(std::clamp(v + .5f, 0.0f, 255.0f)); };
            const int step = blockBytes ? 4 : 1, columns = (w + step - 1) / step;
            for (int by = 0; by < h; by += step)
                for (int bx = 0; bx < w; bx += step)
                {
                    uint8_t rgba[64];
                    bool dirty = false;
                    for (int i = 0; i < step * step; i++)
                    {
                        const int at = std::min(by + i / step, h - 1) * w + std::min(bx + i % step, w - 1);
                        const Pixel& p = image[at];
                        const uint8_t v[] = { byte(p.r), byte(p.g), byte(p.b), byte(p.a) };
                        memcpy(rgba + i * 4, v, 4);
                        dirty |= changed[at] != 0;
                    }
                    if (!dirty) continue;
                    uint8_t* target = &data[offset + (by / step * columns + bx / step) * (blockBytes ? blockBytes : 4)];
                    if (blockBytes) stb_compress_dxt_block(target, rgba, blockBytes == 16, STB_DXT_HIGHQUAL);
                    else { std::swap(rgba[0], rgba[2]); memcpy(target, rgba, 4); }
                }
            offset += blockBytes ? size_t(columns) * ((h + 3) / 4) * blockBytes : size_t(w) * h * 4;

            const int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
            std::vector<Pixel> smaller(nw * nh);
            std::vector<uint8_t> smallerChanged(nw * nh);
            for (int y = 0; y < nh; y++)
                for (int x = 0; x < nw; x++)
                {
                    Pixel sum{};
                    for (int i = 0; i < 4; i++)
                    {
                        const int at = std::min(y * 2 + i / 2, h - 1) * w + std::min(x * 2 + i % 2, w - 1);
                        const Pixel& p = image[at];
                        sum.r += p.r * p.a; sum.g += p.g * p.a; sum.b += p.b * p.a; sum.a += p.a;
                        smallerChanged[y * nw + x] |= changed[at];
                    }
                    const float a = std::max(sum.a, 1e-3f);
                    smaller[y * nw + x] = { sum.r / a, sum.g / a, sum.b / a, sum.a / 4 };
                }
            image = std::move(smaller); changed = std::move(smallerChanged); w = nw; h = nh;
        }
    }
};

// ---- Text ----
struct Style
{
    std::vector<Color> fill;         // from the top of a capital letter to the baseline
    float outline = 0;               // pixels
    Color outlineTop{}, outlineBottom{};
    float glow = 0, glowAlpha = 0;   // soft edge around the outline
    Color glowColor{};
    float shadowDrop = 0, shadowBlur = 0, shadowAlpha = 0;
    float slant = 0;
    bool across = false;             // the fill runs from the first letter to the last
};

struct Label
{
    int x0, y0, x1, y1;              // the part of the texture that the game shows, without neighbours to keep
    const char* text;
    float top, baseline;             // of a capital letter
    float anchor; char align;        // 'l', 'c' or 'r' at x = anchor
    float right = 0;                 // the ink ends before this column, 0: x1
};

static stbtt_fontinfo g_font;
static float g_capHeight;
static constexpr int S = 4;          // samples per pixel
static constexpr float WideLetters = 1.1f; // Rubik is narrower than the game's Eurostile

static std::vector<int> Codepoints(const char* text)
{
    std::vector<int> out;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(text); *p; p++)
        if (*p < 0x80) out.push_back(*p);
        else { out.push_back((*p & 0x1F) << 6 | (p[1] & 0x3F)); p++; } // Cyrillic is two bytes long
    return out;
}

// Squared distance to the nearest set sample (Felzenszwalb).
static std::vector<float> Distance(const std::vector<uint8_t>& mask, int w, int h, uint8_t inside)
{
    std::vector<float> d(w * h);
    for (int i = 0; i < w * h; i++) d[i] = mask[i] == inside ? 0 : 1e9f;
    std::vector<double> f, z; std::vector<int> v; // squares of 5000 do not fit in a float
    auto pass = [&](int n, int start, int stride)
    {
        f.resize(n); v.resize(n); z.resize(n + 1);
        for (int i = 0; i < n; i++) f[i] = d[start + i * stride];
        int k = 0; v[0] = 0; z[0] = -1e20; z[1] = 1e20;
        for (int q = 1; q < n; q++)
        {
            double s;
            while (s = ((f[q] + double(q) * q) - (f[v[k]] + double(v[k]) * v[k])) / (2.0 * (q - v[k])), s <= z[k]) k--;
            v[++k] = q; z[k] = s; z[k + 1] = 1e20;
        }
        for (int q = 0, j = 0; q < n; q++) { while (z[j + 1] < q) j++; d[start + q * stride] = float(double(q - v[j]) * (q - v[j]) + f[v[j]]); }
    };
    for (int x = 0; x < w; x++) pass(h, x, w);
    for (int y = 0; y < h; y++) pass(w, y * w, 1);
    return d;
}

static float Smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); }

static void Draw(std::vector<Pixel>& image, std::vector<uint8_t>& changed, int width, const Label& label, const Style& style, bool onPicture, const std::string& name)
{
    const float cap = label.baseline - label.top, scaleY = cap / g_capHeight;
    const float margin = style.outline + std::max(style.glow, style.shadowBlur * .5f);
    const std::vector<int> text = Codepoints(label.text);

    // Ink box of the whole line in font units.
    std::vector<int> pens;
    int pen = 0;
    for (size_t i = 0; i < text.size(); i++)
    {
        if (!stbtt_FindGlyphIndex(&g_font, text[i])) Fail(name + ": no glyph");
        pens.push_back(pen);
        int advance, bearing;
        stbtt_GetCodepointHMetrics(&g_font, text[i], &advance, &bearing);
        pen += advance + (i + 1 < text.size() ? stbtt_GetCodepointKernAdvance(&g_font, text[i], text[i + 1]) : 0);
    }
    int first, last, unused;
    stbtt_GetCodepointBox(&g_font, text.front(), &first, &unused, &unused, &unused);
    stbtt_GetCodepointBox(&g_font, text.back(), &unused, &unused, &last, &unused);
    const float ink = pens.back() + last - first, lean = style.slant * cap;

    const float right = (label.right ? label.right : label.x1) - margin, left = label.x0 + margin;
    const float room = (label.align == 'c' ? 2 * std::min(label.anchor - left, right - label.anchor)
        : label.align == 'l' ? right - label.anchor : label.anchor - left) - lean;
    const float inkWidth = std::min(ink * scaleY * WideLetters, room), scaleX = inkWidth / ink;
    const float start = label.align == 'l' ? label.anchor : label.align == 'r' ? label.anchor - inkWidth - lean : label.anchor - (inkWidth + lean) / 2;

    // Coverage at S x S samples per pixel.
    const int w = (label.x1 - label.x0) * S, h = (label.y1 - label.y0) * S;
    std::vector<uint8_t> mask(w * h);
    for (size_t i = 0; i < text.size(); i++)
    {
        stbtt_vertex* vertices;
        const int count = stbtt_GetCodepointShape(&g_font, text[i], &vertices);
        // stb keeps vertices in shorts: draw in font units, slanted, and scale while rasterizing.
        for (int v = 0; v < count; v++)
        {
            const float k = style.slant * scaleY / scaleX;
            vertices[v].x += short(lround(vertices[v].y * k));
            vertices[v].cx += short(lround(vertices[v].cy * k));
        }
        Bytes glyph(w * h);
        stbtt__bitmap bitmap{ w, h, w, glyph.data() };
        const float originX = (start - label.x0) * S + (pens[i] - first) * scaleX * S, originY = (label.baseline - label.y0) * S;
        const int offsetX = int(floor(originX)) , offsetY = int(floor(originY));
        stbtt_Rasterize(&bitmap, .2f, vertices, count, scaleX * S, scaleY * S, originX - offsetX, originY - offsetY, -offsetX, -offsetY, 1, nullptr);
        for (int j = 0; j < w * h; j++) mask[j] |= glyph[j] >= 128;
        stbtt_FreeShape(&g_font, vertices);
    }
    for (int x = 0; x < w; x++) if (mask[x] || mask[(h - 1) * w + x]) Fail(name + ": «" + label.text + "» does not fit in height");
    for (int y = 0; y < h; y++) if (mask[y * w] || mask[y * w + w - 1]) Fail(name + ": «" + label.text + "» does not fit in width");

    const std::vector<float> toInk = Distance(mask, w, h, 1);
    auto sample = [&](int x, int y) { return y < 0 ? 1e4f : sqrtf(toInk[y * w + x]) / S; };
    for (int y = label.y0; y < label.y1; y++)
        for (int x = label.x0; x < label.x1; x++)
        {
            Pixel sum{};
            Color outer = style.shadowAlpha ? Color{} : style.glow ? style.glowColor : style.outline ? style.outlineBottom : style.fill.back();
            for (int j = 0; j < S; j++)
                for (int i = 0; i < S; i++)
                {
                    const int sx = (x - label.x0) * S + i, sy = (y - label.y0) * S + j;
                    const float d = sample(sx, sy);
                    const float v = std::clamp((y + (j + .5f) / S - label.top) / cap, 0.0f, 1.0f);
                    const float u = std::clamp((x + (i + .5f) / S - start) / (inkWidth + lean), 0.0f, 1.0f);
                    Pixel p{ 0, 0, 0, 0 }; // premultiplied
                    auto over = [&](Color c, float a) { p = { c.r * a + p.r * (1 - a), c.g * a + p.g * (1 - a), c.b * a + p.b * (1 - a), a + p.a * (1 - a) }; };
                    if (style.shadowAlpha)
                        over({}, style.shadowAlpha * Smooth(1 - (sample(sx, sy - int(style.shadowDrop * S)) - style.outline) / style.shadowBlur));
                    if (style.glow) over(style.glowColor, style.glowAlpha * Smooth(1 - (d - style.outline) / style.glow));
                    if (style.outline && d <= style.outline) over(Mix(style.outlineTop, style.outlineBottom, v), 1);
                    if (d == 0)
                    {
                        const float at = (style.across ? u : v) * (style.fill.size() - 1);
                        const int k = std::min(int(at), int(style.fill.size()) - 2);
                        over(style.fill.size() == 1 ? style.fill[0] : Mix(style.fill[k], style.fill[k + 1], at - k), 1);
                    }
                    sum.r += p.r; sum.g += p.g; sum.b += p.b; sum.a += p.a;
                }
            const float n = S * S, a = sum.a / n;
            Pixel& target = image[y * width + x];
            const Pixel before = target;
            if (onPicture)
                target = { sum.r / n + before.r * (1 - a), sum.g / n + before.g * (1 - a), sum.b / n + before.b * (1 - a), 255 };
            else if (a > .002f) target = { sum.r / sum.a, sum.g / sum.a, sum.b / sum.a, a * 255 };
            else target = { outer.r, outer.g, outer.b, 0 };
            changed[y * width + x] |= onPicture ? a > .002f : before.a > 0 || target.a > 0;
        }
    printf("%-32s %-22s width %3.0f of %3.0f%s\n", name.c_str(), label.text, inkWidth + lean, room + lean, scaleX < scaleY * .8f ? "  narrow" : "");
}

// Takes the white English title off a loading picture: its letters and their shadow are filled in from what is around them.
static void EraseTitle(std::vector<Pixel>& image, std::vector<uint8_t>& changed, int width, int x0, int x1, float threshold)
{
    const int y0 = 0, y1 = 72, w = x1 - x0, h = y1 - y0;
    std::vector<uint8_t> letter(w * h);
    for (int y = 6; y < 64; y++)
        for (int x = 0; x < w; x++)
        {
            const Pixel& p = image[(y + y0) * width + x + x0];
            letter[y * w + x] = std::min({ p.r, p.g, p.b }) > threshold;
        }
    const std::vector<float> d = Distance(letter, w, h, 1);
    std::vector<int> hole;
    for (int y = 1; y < h - 1; y++)
        for (int x = 1; x < w - 1; x++)
            if (d[y * w + x] <= 25)
            {
                hole.push_back((y + y0) * width + x + x0);
                changed[hole.back()] = 1;
            }
    // Start from the nearest untouched pixels on the left and right, then relax.
    for (int at : hole)
    {
        const int y = at / width, x = at % width;
        int l = x, r = x;
        while (l > x0 && changed[y * width + l]) l--;
        while (r < x1 - 1 && changed[y * width + r]) r++;
        const Pixel a = image[y * width + l], b = image[y * width + r];
        const float t = float(x - l) / std::max(1, r - l);
        image[at] = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 255 };
    }
    for (int pass = 0; pass < 400; pass++)
        for (int at : hole)
        {
            const Pixel &a = image[at - 1], &b = image[at + 1], &c = image[at - width], &e = image[at + width];
            image[at] = { (a.r + b.r + c.r + e.r) / 4, (a.g + b.g + c.g + e.g) / 4, (a.b + b.b + c.b + e.b) / 4, 255 };
        }
}

int main(int argc, char** argv)
{
    if (argc != 4) { printf("usage: texgen <Rubik-Bold.ttf> <folder with win32/sprite> <work folder>\n"); return 1; }
    static const Bytes font = ReadFile(argv[1]);
    if (!stbtt_InitFont(&g_font, font.data(), 0)) Fail("bad font");
    int unused, capHeight;
    stbtt_GetCodepointBox(&g_font, 'H', &unused, &unused, &unused, &capHeight);
    g_capHeight = float(capHeight);
    const fs::path game = argv[2], work = argv[3];

    const Color white{ 255, 255, 255 }, black{};
    const Style title{ .fill = { { 255, 246, 190 }, { 255, 236, 176 }, { 255, 208, 122 } }, .outline = 2.2f, .outlineTop = { 150, 4, 0 }, .outlineBottom = { 150, 4, 0 }, .glow = 1.2f, .glowAlpha = .6f, .glowColor = { 150, 4, 0 } };
    const Style loading{ .fill = { white }, .glow = 6, .glowAlpha = .75f };
    const Style name{ .fill = { white, { 246, 246, 246 }, { 206, 206, 206 }, { 192, 192, 192 } }, .outline = 3.4f, .glow = 1.6f, .glowAlpha = .6f, .slant = .16f };
    const Style fresh{ .fill = { { 190, 0, 0 }, { 130, 0, 0 }, { 56, 0, 0 } }, .outline = 1.6f, .outlineTop = white, .outlineBottom = white, .shadowDrop = 2, .shadowBlur = 4, .shadowAlpha = .6f, .slant = .16f };
    const Style plain{ .fill = { white } };
    const Style result{ .fill = { { 232, 234, 236 }, white, { 212, 213, 215 }, white }, .outline = 5, .outlineTop = { 8, 26, 82 }, .outlineBottom = { 0, 60, 138 }, .shadowDrop = 3, .shadowBlur = 8, .shadowAlpha = .45f };
    const Style blue{ .fill = { { 0, 47, 125 } }, .glow = 3.2f, .glowAlpha = .85f, .glowColor = white };
    Style red = blue; red.fill = { { 160, 36, 0 } };
    const Style rank{ .fill = { white }, .outline = 7, .shadowDrop = 3, .shadowBlur = 5, .shadowAlpha = .6f, .slant = .16f };
    const Style winner{ .fill = { white }, .outline = 4.6f, .shadowDrop = 2, .shadowBlur = 5, .shadowAlpha = .6f };
    const Style stage{ .fill = { white }, .shadowDrop = 1, .shadowBlur = 5, .shadowAlpha = .55f };
    auto trick = [&](std::vector<Color> fill, bool across = false) { return Style{ .fill = std::move(fill), .outline = 4.2f, .glow = 1.4f, .glowAlpha = .6f, .slant = .16f, .across = across }; };
    const Style good = trick({ white, white, { 226, 230, 228 } });

    struct Item { Label label; Style style; };
    struct File { std::string path; std::vector<Item> items; float titleThreshold = 0; };
    std::vector<File> files = {
        { "title/title_text", {
            { { 0, 0, 512, 40, "НАТИСНІТЬ START", 8, 32, 256, 'c' }, title },
            { { 0, 40, 512, 80, "НОВА ГРА", 48, 72, 256, 'c' }, title },
            { { 0, 80, 512, 120, "ПРОДОВЖИТИ", 88, 112, 256, 'c' }, title } } },
        { "loading/loading_english", { { { 0, 0, 256, 56, "ЗАВАНТАЖЕННЯ...", 27, 46, 128, 'c' }, loading } } },
        { "goldmedal/goldmedal02", {
            { { 0, 0, 406, 58, "СОНІК", 15, 45, 203, 'c' }, name },
            { { 0, 58, 406, 116, "ШЕДОУ", 73, 103, 203, 'c' }, name },
            { { 0, 116, 406, 174, "СІЛЬВЕР", 131, 161, 203, 'c' }, name },
            { { 0, 174, 406, 232, "ОСТАННІЙ ЕПІЗОД", 189, 219, 203, 'c' }, name } } },
        { "tag_character/tag_character01", {
            { { 0, 0, 406, 58, "СОНІК", 15, 45, 203, 'c' }, name },
            { { 0, 58, 406, 116, "ШЕДОУ", 73, 103, 203, 'c' }, name },
            { { 0, 116, 406, 174, "СІЛЬВЕР", 131, 161, 203, 'c' }, name } } },
        { "new_text", { { { 0, 0, 128, 28, "НОВЕ", 4, 18, 65.5f, 'c' }, fresh } } },
        { "pausemenu/pausemenu01", { { { 580, 18, 735, 48, "МІСІЯ", 23, 44.5f, 658.5f, 'c' }, plain } } },
        { "result/result01English", { { { 0, 0, 512, 90, "РЕЗУЛЬТАТ", 18, 64, 256, 'c' }, result } } },
        { "result/resultbonus_text_English", {
            { { 38, 92, 236, 124, "УСЬОГО КІЛЕЦЬ", 98.5f, 119.5f, 43, 'l' }, blue },
            { { 38, 130, 266, 162, "УСЬОГО ОЧОК", 135.5f, 156.5f, 43, 'l' }, blue },
            { { 38, 169, 136, 201, "РАНГ", 174.5f, 195.5f, 44, 'l' }, red },
            { { 65, 207, 136, 243, "КІЛЬЦЯ", 218, 233, 68, 'l' }, blue },
            { { 38, 248, 108, 280, "ЧАС", 256, 271, 44, 'l' }, blue },
            { { 38, 287, 133, 319, "ОЧКИ", 296, 311, 44, 'l' }, blue },
            { { 38, 326, 201, 358, "БОНУС ЗА ЧАС", 334, 349, 45, 'l' }, blue },
            { { 38, 364, 201, 396, "БОНУС ЗА КІЛЬЦЯ", 372, 387, 45, 'l' }, blue },
            { { 38, 404, 252, 436, "БОНУС ЗА РАНГ", 410.5f, 431.5f, 43, 'l' }, blue },
            { { 312, 95, 453, 127, "РЕКОРД", 104, 119, 320, 'l' }, blue } } },
        { "result/ring_text_English", {
            { { 48, 4, 245, 36, "УСЬОГО КІЛЕЦЬ", 10.5f, 31.5f, 53, 'l' }, blue },
            { { 74, 43, 145, 79, "КІЛЬЦЯ", 53, 68, 77, 'l' }, blue } } },
        { "battle_result/battle_result_English", {
            { { 0, 2, 227, 152, "1-й", 30, 124, 113, 'c' }, rank },
            { { 227, 2, 457, 152, "2-й", 40, 111, 340, 'c' }, rank },
            { { 0, 152, 230, 302, "3-й", 194, 265, 113, 'c' }, rank },
            { { 230, 152, 460, 302, "4-й", 194, 265, 340, 'c' }, rank } } },
        { "battle_result/congratulastions_English", { { { 0, 0, 1024, 128, "ПЕРЕМОГА!", 50, 97.5f, 512, 'c' }, winner } } },
    };
    File tricks{ "trickpoint/trickpoint_English", {} };
    const std::pair<const char*, Style> words[] = {
        { "ЧУДОВО!", good }, { "ДОБРЕ!", good }, { "ВІРТУОЗНО!", good }, { "КРУТО!", good }, { "МИСЛИВЕЦЬ!", good },
        { "ДВІЧІ!", trick({ { 190, 230, 255 }, { 110, 200, 245 }, { 24, 160, 222 } }) },
        { "ТРИЧІ!", trick({ { 250, 205, 232 }, { 240, 130, 195 }, { 224, 36, 150 } }) },
        { "ВРАЖАЄ!", trick({ { 206, 255, 40 }, { 140, 250, 30 }, { 60, 226, 36 } }) },
        { "ЕКСТРИМ!", trick({ { 255, 50, 50 }, { 255, 140, 50 }, { 255, 232, 60 } }) },
        { "ІДЕАЛЬНО!!", trick({ { 255, 50, 50 }, { 225, 40, 215 }, { 90, 60, 250 }, { 60, 220, 250 }, { 80, 245, 90 }, { 250, 215, 50 }, { 255, 70, 50 } }, true) } };
    for (int i = 0; i < 10; i++)
        tricks.items.push_back({ { 0, i * 50, 512, i * 50 + 50, words[i].first, i * 50 + 10.0f, i * 50 + 40.0f, 503, 'r' }, words[i].second });
    files.push_back(tricks);

    const std::tuple<const char*, const char*, float, float> stages[] = {
        { "aqa", "ПІДВОДНА БАЗА", 60, 185 }, { "csc", "МІСТО ЛИХА", 59, 185 }, { "dtd", "ПІЩАНА ПУСТЕЛЯ", 60, 145 }, { "end", "КІНЕЦЬ СВІТУ", 60, 185 },
        { "flc", "ВОГНЯНЕ ЯДРО", 59, 185 }, { "kdv", "КОРОЛІВСЬКА ДОЛИНА", 57, 165 }, { "rct", "ШАЛЕНИЙ ПОТЯГ", 60, 185 }, { "tpj", "ТРОПІЧНІ ДЖУНГЛІ", 60, 185 },
        { "twn_a", "СОЛЕАННА", 60, 185 }, { "twn_b", "СОЛЕАННА", 60, 185 }, { "twn_c", "СОЛЕАННА", 58, 185 }, { "wap", "БІЛИЙ АКРОПОЛЬ", 60, 185 }, { "wvo", "ОКЕАН ХВИЛЬ", 60, 185 } };
    for (const auto& [code, text, baseline, threshold] : stages)
        files.push_back({ std::string("interlude/stagetitle/stage_") + code, { { { 0, 0, 1280, 80, text, baseline - 45, baseline, 640, 'c' }, stage } }, threshold });

    for (const File& file : files)
    {
        Bytes bytes = ReadFile(game / "win32/sprite" / (file.path + (file.path == "loading/loading_english" ? ".xncp" : ".dds")));
        if (file.path == "loading/loading_english") // this layout carries its 256x256 DXT5 texture inside
        {
            static const char magic[] = "DDS |";
            auto at = std::search(bytes.begin(), bytes.end(), magic, magic + 5);
            if (bytes.end() - at < 65664) Fail("no texture in loading_english.xncp");
            bytes = Bytes(at, at + 65664);
        }
        Texture texture(bytes);
        std::vector<Pixel> image = texture.Decode();
        std::vector<uint8_t> changed(image.size());
        if (file.titleThreshold) EraseTitle(image, changed, texture.width, 290, 1020, file.titleThreshold);
        for (const Item& item : file.items) Draw(image, changed, texture.width, item.label, item.style, file.titleThreshold > 0, file.path);
        texture.Encode(std::move(image), std::move(changed));

        std::string flat = file.path;
        std::replace(flat.begin(), flat.end(), '/', '_');
        for (const auto& [folder, data] : { std::pair{ "old", &bytes }, { "new", &texture.data } })
        {
            fs::create_directories(work / folder);
            std::ofstream(work / folder / (flat + ".dds"), std::ios::binary).write(reinterpret_cast<const char*>(data->data()), data->size());
        }
    }
}
