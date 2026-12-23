#include "ukrainian_patches.h"
#include <api/Marathon.h>
#include <decompressor.h>
#include <imgui_internal.h>
#include <kernel/memory.h>
#include <res/localization/uk_fonts.bin.h>
#include <res/localization/uk_text.bin.h>
#include <user/config.h>

namespace
{
    // One set of drawn letters in uk_fonts.bin, written by switch/localization/fontgen.cpp.
    struct GlyphSheet
    {
        uint32_t cellWidth;
        uint32_t cellHeight;
        const uint16_t* advances; // 1/64 pixel
        const uint8_t* pixels;
    };

    enum SheetIndex { SheetFont, SheetFont2, SheetFont3, SheetRodin, SheetNewRodin, SheetCount };

    struct FontData
    {
        std::unique_ptr<uint8_t[]> data = decompressZstd(g_uk_fonts, g_uk_fonts_uncompressed_size);
        uint32_t count;
        const uint16_t* characters;
        std::array<GlyphSheet, SheetCount> sheets;

        FontData()
        {
            auto pCursor = reinterpret_cast<const uint16_t*>(data.get());

            count = *pCursor++;
            characters = pCursor;
            pCursor += count;

            for (auto& rSheet : sheets)
            {
                rSheet.cellWidth = *pCursor++;
                rSheet.cellHeight = *pCursor++;
                rSheet.advances = pCursor;
                rSheet.pixels = reinterpret_cast<const uint8_t*>(pCursor + count);
                pCursor += count + rSheet.cellWidth * rSheet.cellHeight * count / sizeof(uint16_t);
            }
        }
    };

    const FontData& GetFontData()
    {
        static const FontData s_fontData;
        return s_fontData;
    }

    // Letters that look like Latin ones are the game's own.
    char16_t GetLatinTwin(char16_t character)
    {
        constexpr std::u16string_view CYRILLIC = u"АВЕІЇКМНОРСТХаеіїорсух";
        constexpr std::u16string_view LATIN    = u"ABEI\u00CFKMHOPCTXaei\u00EFopcyx";
        static_assert(CYRILLIC.size() == LATIN.size());

        const auto index = CYRILLIC.find(character);

        return index != std::u16string_view::npos ? LATIN[index] : 0;
    }

    // The two heading fonts have no free cells left, so the letters take those of accented Latin letters.
    // Lines that are still in English show the plain letter instead.
    constexpr std::string_view PLAIN_LETTERS = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo-ouuuuypy";
    static_assert(PLAIN_LETTERS.size() == 0x40);

    // The character whose cell the letter takes, 0 if it has a twin.
    uint8_t GetReusedCharacter(uint32_t index)
    {
        static const auto s_characters = []
        {
            const auto& rFontData = GetFontData();
            std::vector<uint8_t> result(rFontData.count);
            uint32_t slot = 0;

            for (uint32_t i = 0; i < rFontData.count; i++)
            {
                if (GetLatinTwin(rFontData.characters[i]))
                    continue;

                // These two are the twins of Ї and ї.
                if (slot == 0x0F || slot == 0x2F)
                    slot++;

                assert(slot < PLAIN_LETTERS.size());
                result[i] = 0xC0 + slot++;
            }

            return result;
        }();

        return s_characters[index];
    }

    uint8_t GetPlainCharacter(uint8_t reusedCharacter)
    {
        return PLAIN_LETTERS[reusedCharacter - 0xC0];
    }

    std::pair<uint32_t, uint32_t> GetCell(SheetIndex font, uint32_t index)
    {
        // The main font has 73x73 cells and uses 48 rows.
        if (font == SheetFont)
            return { index % 73, 48 + index / 73 };

        // Cells are in character order, without 0x80-0x9F.
        const uint32_t columns = font == SheetFont2 ? 27 : 16;
        const uint32_t cell = GetReusedCharacter(index) - 0x40;

        return { cell % columns, cell / columns };
    }

    constexpr uint32_t LAST_CHARACTER = 0x2122;

    uint32_t AllocateGuest(size_t size)
    {
        return g_memory.MapVirtual(Guest_New(size));
    }
}

bool Ukrainian::IsActive()
{
    static const bool s_isActive = Config::Language == ELanguage::Ukrainian;
    return s_isActive;
}

std::string* Ukrainian::Find(std::string_view book, std::string_view key)
{
    // uk_text.bin: "book/key\0text\0" repeated.
    static auto s_text = []
    {
        std::unordered_map<std::string, std::string> result;

        const auto data = decompressZstd(g_uk_text, g_uk_text_uncompressed_size);
        auto pCursor = reinterpret_cast<const char*>(data.get());
        const auto pEnd = pCursor + g_uk_text_uncompressed_size;

        while (pCursor < pEnd)
        {
            const std::string_view name = pCursor;
            const std::string_view text = name.data() + name.size() + 1;

            result.emplace(name, text);
            pCursor = text.data() + text.size() + 1;
        }

        return result;
    }();

    std::string name;
    name.reserve(book.size() + key.size() + 1);
    name.append(book).append(1, '/').append(key);

    const auto it = s_text.find(name);

    return it != s_text.end() ? &it->second : nullptr;
}

std::vector<uint8_t> Ukrainian::PatchFontTexture(uint64_t hash, const uint8_t* data, size_t dataSize)
{
    // text/font.dds, font2.dds and font3.dds: 8-bit alpha, one level.
    static constexpr std::array<uint64_t, 3> s_hashes = { 0x529DA34C47964A15, 0x66C5045B7BE491A2, 0xBA8A679C52A17E54 };

    const auto it = std::find(s_hashes.begin(), s_hashes.end(), hash);

    if (it == s_hashes.end() || !IsActive())
        return {};

    const auto font = SheetIndex(it - s_hashes.begin());
    const auto& rFontData = GetFontData();
    const auto& rSheet = rFontData.sheets[font];

    std::vector<uint8_t> result(data, data + dataSize);

    const auto width = *reinterpret_cast<const uint32_t*>(data + 16);

    for (uint32_t i = 0; i < rFontData.count; i++)
    {
        if (GetLatinTwin(rFontData.characters[i]))
            continue;

        const auto [column, row] = GetCell(font, i);

        for (uint32_t y = 0; y < rSheet.cellHeight; y++)
        {
            memcpy(&result[128 + (row * rSheet.cellHeight + y) * width + column * rSheet.cellWidth],
                rSheet.pixels + (i * rSheet.cellHeight + y) * rSheet.cellWidth, rSheet.cellWidth);
        }
    }

    return result;
}

// Load font map (.ftm): which cell of the texture a character is in.
PPC_FUNC_IMPL(__imp__sub_82659338);
PPC_FUNC(sub_82659338)
{
    const auto pFontMap = base + ctx.r3.u32;

    __imp__sub_82659338(ctx, base);

    if (!ctx.r3.u32 || !Ukrainian::IsActive())
        return;

    struct Cell { uint8_t column; uint8_t row; be<uint16_t> texture; };

    auto& rLastPage = *reinterpret_cast<be<uint16_t>*>(pFontMap + 106);
    const auto pPages = reinterpret_cast<be<uint32_t>*>(base + *reinterpret_cast<be<uint32_t>*>(pFontMap + 108));
    const auto pLatin = reinterpret_cast<Cell*>(base + pPages[0]);

    // Tell the fonts apart by the cell of "A".
    SheetIndex font;

    if (pLatin['A'].column == 33 && pLatin['A'].row == 0)
        font = SheetFont;
    else if (pLatin['A'].column == 6 && pLatin['A'].row == 1)
        font = SheetFont2;
    else if (pLatin['A'].column == 1 && pLatin['A'].row == 2)
        font = SheetFont3;
    else
        return;

    // The file has room for all 256 pages even if it only uses the first one.
    rLastPage = 0xFF;

    const auto& rFontData = GetFontData();

    if (font != SheetFont)
    {
        for (uint32_t i = 0; i < rFontData.count; i++)
        {
            if (const auto character = GetReusedCharacter(i))
                pLatin[character] = pLatin[GetPlainCharacter(character)];
        }
    }

    // Pages are the same each time a font is loaded and are never freed.
    static std::array<std::array<uint32_t, 256>, 3> s_pages{};

    for (uint32_t i = 0; i < rFontData.count; i++)
    {
        const auto page = rFontData.characters[i] >> 8;

        if (!pPages[page])
        {
            auto& rNewPage = s_pages[font][page];

            if (!rNewPage)
            {
                rNewPage = AllocateGuest(256 * sizeof(Cell));
                memset(base + rNewPage, 0xFF, 256 * sizeof(Cell));
            }

            pPages[page] = rNewPage;
        }

        auto& rCell = reinterpret_cast<Cell*>(base + pPages[page])[rFontData.characters[i] & 0xFF];

        if (const auto twin = GetLatinTwin(rFontData.characters[i]))
        {
            rCell = pLatin[twin];
            continue;
        }

        const auto [column, row] = GetCell(font, i);

        rCell = { uint8_t(column), uint8_t(row), 0 };
    }
}

// Load font proportions (.pfi): the width of each character.
PPC_FUNC_IMPL(__imp__sub_826594C0);
PPC_FUNC(sub_826594C0)
{
    const auto pProportions = base + ctx.r3.u32;

    __imp__sub_826594C0(ctx, base);

    if (!ctx.r3.u32 || !Ukrainian::IsActive())
        return;

    constexpr uint16_t SPACING = 1; // pixels between letters, the game has 2: Ukrainian lines look stretched with it

    const auto defaultWidth = pProportions[106];
    const auto firstCharacter = uint32_t(*reinterpret_cast<be<uint16_t>*>(pProportions + 108));
    auto& rLastCharacter = *reinterpret_cast<be<uint16_t>*>(pProportions + 110);
    auto& rCount = *reinterpret_cast<be<uint32_t>*>(pProportions + 112);
    auto& rWidths = *reinterpret_cast<be<uint32_t>*>(pProportions + 116);

    // Tell the fonts apart by the default width.
    static constexpr std::array<uint8_t, 3> s_defaultWidths = { 0x1C, 0x25, 0x1F };

    const auto it = std::find(s_defaultWidths.begin(), s_defaultWidths.end(), defaultWidth);

    if (it == s_defaultWidths.end() || firstCharacter != 0x20 || rLastCharacter != 0xFF)
        return;

    const auto font = SheetIndex(it - s_defaultWidths.begin());
    const auto& rFontData = GetFontData();

    if (font == SheetFont)
        *reinterpret_cast<be<uint16_t>*>(pProportions + 104) = SPACING;

    static std::array<uint32_t, 3> s_widths{};
    auto& rNewWidths = s_widths[font];

    if (!rNewWidths)
    {
        const auto widths = AllocateGuest(LAST_CHARACTER - firstCharacter + 1);
        const auto pWidths = base + widths - firstCharacter;

        memset(base + widths, defaultWidth, LAST_CHARACTER - firstCharacter + 1);
        memcpy(base + widths, base + rWidths, rCount);

        for (uint32_t i = 0; i < rFontData.count; i++)
        {
            if (const auto twin = GetLatinTwin(rFontData.characters[i]))
            {
                pWidths[rFontData.characters[i]] = pWidths[twin];
                continue;
            }

            if (font != SheetFont)
            {
                const auto character = GetReusedCharacter(i);
                pWidths[character] = pWidths[GetPlainCharacter(character)];
            }

            pWidths[rFontData.characters[i]] = std::min<uint32_t>((rFontData.sheets[font].advances[i] + 32) / 64, defaultWidth);
        }

        rNewWidths = widths;
    }

    rLastCharacter = LAST_CHARACTER;
    rCount = LAST_CHARACTER - firstCharacter + 1;
    rWidths = rNewWidths;
}

void Ukrainian::AddGlyphs(ImFontAtlas& atlas, std::vector<uint8_t>& dds)
{
    constexpr size_t HEADER_SIZE = 148; // with the DX10 part
    constexpr float SCALE = 1.191f;     // atlas pixels per font unit
    constexpr uint8_t ALPHA = 255;      // the shader multiplies the color by it, letters are grey with less
    constexpr float PADDING = 4.0f;     // half of the distance range, in pixels
    constexpr float BASELINE = 23.0f;   // in font units from the top of a cell without its padding
    constexpr float RODIN_BASELINE = 21.16f, NEW_RODIN_BASELINE = 21.88f; // of the Latin letters, measured

    const auto& rFontData = GetFontData();
    const auto width = uint32_t(atlas.TexWidth);
    const auto oldHeight = uint32_t(atlas.TexHeight);
    auto height = oldHeight;

    if (dds.size() != HEADER_SIZE + size_t(width) * height * 4)
        return;

    for (const auto font : { SheetRodin, SheetNewRodin })
    {
        const auto& rSheet = rFontData.sheets[font];
        const auto columns = width / rSheet.cellWidth;

        height += (rFontData.count + columns - 1) / columns * rSheet.cellHeight;
    }

    dds.resize(HEADER_SIZE + size_t(width) * height * 4);
    *reinterpret_cast<uint32_t*>(&dds[12]) = height;
    atlas.TexHeight = int(height);
    atlas.TexUvScale.y = 1.0f / height;

    const auto rescale = float(oldHeight) / height;

    atlas.TexUvWhitePixel.y *= rescale;

    for (auto& rLine : atlas.TexUvLines)
    {
        rLine.y *= rescale;
        rLine.w *= rescale;
    }

    // The atlas is one block of memory: its arrays have to be moved out before they can grow.
    const auto detach = [](auto& rVector)
    {
        auto copy = rVector;
        rVector.Data = nullptr;
        rVector.Size = rVector.Capacity = 0;
        rVector.swap(copy);
    };

    for (auto pFont : atlas.Fonts)
    {
        detach(pFont->Glyphs);
        detach(pFont->IndexAdvanceX);
        detach(pFont->IndexLookup);

        for (auto& rGlyph : pFont->Glyphs)
        {
            rGlyph.V0 *= rescale;
            rGlyph.V1 *= rescale;
        }
    }

    auto rowY = oldHeight;

    for (const auto font : { SheetRodin, SheetNewRodin })
    {
        // Fonts of the atlas: default, Rodin, New Rodin, Arial.
        const auto pFont = atlas.Fonts[font == SheetRodin ? 1 : 2];
        const auto& rSheet = rFontData.sheets[font];
        const auto columns = width / rSheet.cellWidth;

        for (uint32_t i = 0; i < rFontData.count; i++)
        {
            // Quotes and dashes the font already has are used by the other languages.
            if (pFont->FindGlyphNoFallback(rFontData.characters[i]))
                continue;

            if (const auto twin = GetLatinTwin(rFontData.characters[i]))
            {
                if (const auto pGlyph = pFont->FindGlyphNoFallback(twin))
                {
                    const auto glyph = *pGlyph; // AddGlyph can move the array
                    pFont->AddGlyph(nullptr, rFontData.characters[i], glyph.X0, glyph.Y0, glyph.X1, glyph.Y1, glyph.U0, glyph.V0, glyph.U1, glyph.V1, glyph.AdvanceX);
                    continue;
                }
            }

            const auto cellX = i % columns * rSheet.cellWidth;
            const auto cellY = rowY + i / columns * rSheet.cellHeight;

            for (uint32_t y = 0; y < rSheet.cellHeight; y++)
            {
                for (uint32_t x = 0; x < rSheet.cellWidth; x++)
                {
                    const auto pixel = rSheet.pixels[(i * rSheet.cellHeight + y) * rSheet.cellWidth + x];
                    const auto pTexel = &dds[HEADER_SIZE + (size_t(cellY + y) * width + cellX + x) * 4];

                    memset(pTexel, pixel, 3);
                    pTexel[3] = ALPHA;
                }
            }

            const auto left = -PADDING / SCALE;
            const auto top = (font == SheetRodin ? RODIN_BASELINE : NEW_RODIN_BASELINE) - BASELINE - PADDING / SCALE;

            pFont->AddGlyph(nullptr, rFontData.characters[i],
                left, top, left + rSheet.cellWidth / SCALE, top + rSheet.cellHeight / SCALE,
                float(cellX) / width, float(cellY) / height, float(cellX + rSheet.cellWidth) / width, float(cellY + rSheet.cellHeight) / height,
                rFontData.sheets[font].advances[i] / 64.0f / SCALE);
        }

        rowY += (rFontData.count + columns - 1) / columns * rSheet.cellHeight;
    }

    for (auto pFont : atlas.Fonts)
        pFont->BuildLookupTable();
}
