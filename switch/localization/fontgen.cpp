// Draws the Ukrainian letters for the game's three bitmap fonts and for the port's two SDF fonts.
//   g++ -O2 -I../../thirdparty/imgui fontgen.cpp -o fontgen && ./fontgen <Rubik-Regular.ttf> <Rubik-Bold.ttf> <out dir>
// Output: uk_fonts.bin (embedded in the build, see MarathonRecomp/locale/ukrainian.cpp) and *.pgm sheets to look at.
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <imstb_truetype.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static const char16_t Chars[] =
    u"АБВГҐДЕЄЖЗИІЇЙКЛМНОПРСТУФХЦЧШЩЬЮЯ"
    u"абвгґдеєжзиіїйклмнопрстуфхцчшщьюя"
    u"’“”„–—…№";
static constexpr int CharCount = sizeof(Chars) / sizeof(Chars[0]) - 1;
static_assert(CharCount == 74);

struct Font { std::vector<uint8_t> data; stbtt_fontinfo info; };

static void Load(Font& font, const char* path)
{
    FILE* file = fopen(path, "rb");
    if (!file) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
    fseek(file, 0, SEEK_END);
    font.data.resize(ftell(file));
    rewind(file);
    if (fread(font.data.data(), 1, font.data.size(), file) != font.data.size() || !stbtt_InitFont(&font.info, font.data.data(), 0)) exit(1);
    fclose(file);
}

// Sizes in pixels of the target sheet, measured on the original letters.
struct Spec
{
    const char* name;
    const Font* font;
    int cellW, cellH;
    float capHeight, xHeight, baseline; // baseline: the first row below the letters
    float hWidth, nWidth;               // ink widths of H and n
    float weight;                       // added to every edge
    float thinUpper, thinLower;         // then taken off the left and right edges
    float sideUpper, sideLower, right;  // space left of H and n; how much of it (or, in the game's fonts, how many pixels) is on the right
    bool flat;                          // round letters are exactly as high as straight ones
    float top, bottom;                  // rows the ink has to stay in
    bool sdf;
};

static constexpr int S = 8;          // oversampling
static constexpr float SdfRange = 8; // pixels, as in the shader (imgui_ps.hlsl) and msdf-atlas-gen

struct Glyph { std::vector<uint8_t> pixels; float x0, advance; };

static void Box(const Font& f, int c, float& x0, float& y0, float& x1, float& y1)
{
    int a, b, d, e;
    if (!stbtt_GetCodepointBox(&f.info, c, &a, &b, &d, &e)) { fprintf(stderr, "no glyph U+%04X\n", c); exit(1); }
    x0 = a; y0 = b; x1 = d; y1 = e;
}

static Glyph Draw(const Spec& spec, char16_t c)
{
    float x0, y0, x1, y1;
    const bool lower = c >= 0x430 && c != 0x490;
    Box(*spec.font, lower ? 0x43D : 'H', x0, y0, x1, y1);
    const float grow = 2 * spec.weight;
    const float thin = lower ? spec.thinLower : spec.thinUpper;
    const float edge = spec.weight - thin; // how far a vertical edge moves
    float sx = ((lower ? spec.nWidth : spec.hWidth) - 2 * edge) / (x1 - x0);
    const float straightBearing = x0, widestInk = 1.3f * (x1 - x0); // Rubik's Ж and Ю are too wide next to the game's letters
    Box(*spec.font, lower ? 'x' : 'H', x0, y0, x1, y1);
    const float height = y1;
    float sy = ((lower ? spec.xHeight : spec.capHeight) - grow) / height;

    Box(*spec.font, c, x0, y0, x1, y1);
    sx = std::min(sx, sx * widestInk / (x1 - x0));
    int advance, bearing;
    stbtt_GetCodepointHMetrics(&spec.font->info, c, &advance, &bearing);

    float base = spec.baseline - spec.weight;
    if (spec.flat)
    {
        const bool roundBottom = y0 < 0 && y0 > -0.04f * height, roundTop = y1 > height && y1 < 1.04f * height;
        const float bottomY = roundBottom ? y0 : 0;
        sy *= height / ((roundTop ? y1 : height) - bottomY);
        base += bottomY * sy;
    }
    if (y1 * sy > base - spec.top - spec.weight) sy = (base - spec.top - spec.weight) / y1;
    float syDown = sy;
    if (y0 < 0 && -y0 * sy > spec.bottom - spec.baseline) syDown = (spec.bottom - spec.baseline) / -y0;

    const float pad = spec.sdf ? SdfRange / 2 : 0;
    const float side = lower ? spec.sideLower : spec.sideUpper;
    float left = (spec.sdf ? side * std::max(0.0f, bearing / straightBearing) : side) + edge;
    const float widest = spec.cellW - 2 * pad - 1 - edge;
    if (left + (x1 - x0) * sx > widest) { left = side + edge; sx = std::min(sx, (widest - left) / (x1 - x0)); }

    // One high resolution bitmap; rows below the baseline may be squeezed separately.
    const int w = spec.cellW * S, h = spec.cellH * S;
    std::vector<uint8_t> big(size_t(w) * h);
    int bx0, by0, bx1, by1;
    const int glyph = stbtt_FindGlyphIndex(&spec.font->info, c);
    stbtt_GetGlyphBitmapBox(&spec.font->info, glyph, sx * S, sy * S, &bx0, &by0, &bx1, &by1);
    std::vector<uint8_t> raw(size_t(bx1 - bx0) * (by1 - by0));
    stbtt_MakeGlyphBitmap(&spec.font->info, raw.data(), bx1 - bx0, by1 - by0, bx1 - bx0, sx * S, sy * S, glyph);
    const int ox = int(std::lround((left + pad - x0 * sx) * S)), oy = int(std::lround((base + pad) * S));
    for (int y = 0; y < h; y++)
    {
        int source = y - oy;
        if (source > 0) source = int(source * sy / syDown);
        source -= by0;
        if (source < 0 || source >= by1 - by0) continue;
        for (int x = 0; x < w; x++)
        {
            const int sourceX = x - ox - bx0;
            if (sourceX >= 0 && sourceX < bx1 - bx0) big[size_t(y) * w + x] = raw[size_t(source) * (bx1 - bx0) + sourceX] > 127;
        }
    }

    for (int y = 0; y < h; y++)
    {
        const std::vector<uint8_t> row(&big[size_t(y) * w], &big[size_t(y) * w] + w);
        const int reachX = int(std::lround(thin * S));
        for (int x = 0; x < w; x++)
            for (int i = -reachX; i <= reachX && big[size_t(y) * w + x]; i++)
                big[size_t(y) * w + x] = x + i >= 0 && x + i < w && row[x + i];
    }

    // Signed distance to the edge (positive inside), then the weight, then either coverage or the SDF.
    const int reach = int(std::ceil((spec.sdf ? SdfRange / 2 : 1) + std::fabs(spec.weight))) * S;
    const auto distance = [&](int px, int py)
    {
        const bool inside = big[size_t(py) * w + px];
        int best = reach * reach;
        for (int y = std::max(0, py - reach); y <= std::min(h - 1, py + reach); y++)
        {
            const int dy = (y - py) * (y - py);
            if (dy >= best) continue;
            const uint8_t* row = &big[size_t(y) * w];
            for (int x = std::max(0, px - reach); x <= std::min(w - 1, px + reach); x++)
                if (bool(row[x]) != inside) best = std::min(best, dy + (x - px) * (x - px));
        }
        const float d = (std::sqrt(float(best)) - 0.5f) / S;
        return (inside ? d : -d) + spec.weight;
    };

    Glyph result;
    result.pixels.resize(size_t(spec.cellW) * spec.cellH);
    for (int y = 0; y < spec.cellH; y++)
        for (int x = 0; x < spec.cellW; x++)
        {
            float value = 0;
            if (spec.sdf)
                value = 0.5f + distance(x * S + S / 2, y * S + S / 2) / SdfRange;
            else
            {
                for (int j = 0; j < S; j++)
                    for (int i = 0; i < S; i++)
                        value += distance(x * S + i, y * S + j) > 0;
                value /= S * S;
            }
            result.pixels[size_t(y) * spec.cellW + x] = uint8_t(std::lround(std::clamp(value, 0.0f, 1.0f) * 255));
        }
    result.x0 = pad;
    const float inkEnd = left + (x1 - x0) * sx + edge;
    result.advance = spec.sdf ? inkEnd + side * spec.right * std::max(0.0f, (advance - x1) / straightBearing) : std::round(inkEnd) + spec.right;
    return result;
}

int main(int argc, char** argv)
{
    if (argc != 4) { fprintf(stderr, "usage: fontgen <regular.ttf> <bold.ttf> <out dir>\n"); return 1; }
    static Font regular, bold;
    Load(regular, argv[1]);
    Load(bold, argv[2]);

    // The port's fonts are 24 units high and drawn at 1.191 pixels per unit in the atlas.
    static constexpr float K = 1.191f;
    const Spec specs[] =
    {
        { "font",     &regular, 28, 28, 21.2f, 15.2f, 24.1f, 15.6f, 13, 0.08f, 0, 0, 1, 1, 0, true, 1, 27, false },
        { "font2",    &bold,    37, 50, 27.2f, 21.2f, 39.1f, 26, 21, -0.2f, 0.7f, 0.2f, 1, 1, 1, false, 4, 45, false },
        { "font3",    &bold,    31, 41, 22.2f, 17.7f, 31.8f, 21.6f, 16.8f, -0.2f, 0.7f, 0.2f, 1, 1, 1, false, 2, 36, false },
        { "rodin",    &regular, 44, 44, 18.75f * K, 13.5f * K, 23 * K, 14.2f * K, 11.7f * K, 0.15f, 0, 0, 2.26f * K, 1.81f * K, 1, false, 1, 35, true },
        { "newrodin", &bold,    48, 44, 19.65f * K, 15.15f * K, 23 * K, 18.9f * K, 15.3f * K, 0.1f, 0.8f, 0.4f, 1.3f * K, 1.15f * K, 1, false, 1, 35, true },
    };

    const std::string dir = argv[3];
    std::vector<uint8_t> bin;
    const auto put16 = [&](int v) { bin.push_back(uint8_t(v)); bin.push_back(uint8_t(v >> 8)); };
    put16(CharCount);
    for (int i = 0; i < CharCount; i++) put16(Chars[i]);
    for (const Spec& spec : specs)
    {
        std::vector<uint8_t> sheet(size_t(spec.cellW) * CharCount * spec.cellH);
        std::vector<Glyph> glyphs;
        for (int i = 0; i < CharCount; i++)
        {
            glyphs.push_back(Draw(spec, Chars[i]));
            for (int y = 0; y < spec.cellH; y++)
                std::copy_n(&glyphs[i].pixels[size_t(y) * spec.cellW], spec.cellW, &sheet[size_t(y) * spec.cellW * CharCount + size_t(i) * spec.cellW]);
        }
        put16(spec.cellW);
        put16(spec.cellH);
        for (const Glyph& glyph : glyphs) put16(int(std::lround(glyph.advance * 64)));
        for (const Glyph& glyph : glyphs) bin.insert(bin.end(), glyph.pixels.begin(), glyph.pixels.end());

        FILE* file = fopen((dir + "/" + spec.name + ".pgm").c_str(), "wb");
        fprintf(file, "P5 %d %d 255\n", spec.cellW * CharCount, spec.cellH);
        fwrite(sheet.data(), 1, sheet.size(), file);
        fclose(file);
    }
    FILE* file = fopen((dir + "/uk_fonts.bin").c_str(), "wb");
    if (!file || fwrite(bin.data(), 1, bin.size(), file) != bin.size()) return 1;
    fclose(file);
    printf("%d glyphs, %zu bytes\n", CharCount, bin.size());
}
