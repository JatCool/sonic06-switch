#pragma once

struct ImFontAtlas;

// The game has no Ukrainian: it is told the language is English, and its English text and fonts are replaced in memory.
// Data comes from switch/localization (see its README).
namespace Ukrainian
{
    // True if the game itself was started in Ukrainian. Its fonts are only loaded once, so a later change waits for a restart.
    bool IsActive();

    // Translation of a line, or nullptr. "book" is the game's text book, or "port"/"config" for this port's own menus.
    std::string* Find(std::string_view book, std::string_view key);

    // Returns the texture with Ukrainian letters if this DDS is one of the game's fonts, otherwise an empty vector.
    std::vector<uint8_t> PatchFontTexture(uint64_t hash, const uint8_t* data, size_t dataSize);

    // Adds Ukrainian letters to the port's own font atlas: more rows in the RGBA8 DDS, more glyphs in its fonts.
    void AddGlyphs(ImFontAtlas& atlas, std::vector<uint8_t>& dds);
}
