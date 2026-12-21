// Host helper for the Switch DKSH shader build (see toolchains/gen_dksh_cache.ps1).
//   dksh_pack extract <shader_cache.cpp> <outdir>   : writes <HASH>.spv (plain SPIR-V) for every cache entry
//   dksh_pack pack <indir> <out.cpp>                : packs <HASH>.dksh files into a zstd blob + sorted entry table
#include <algorithm>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <smolv.h>
#include <zstd.h>

namespace fs = std::filesystem;

static std::string readText(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) { fprintf(stderr, "cannot read %s\n", path); exit(1); }
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}

static std::vector<uint8_t> readBin(const fs::path& path)
{
    std::ifstream f(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
}

// Parses "name[] = {1,2,3,};" into bytes.
static std::vector<uint8_t> parseArray(const std::string& t, const char* name)
{
    size_t p = t.find(name);
    if (p == std::string::npos) { fprintf(stderr, "%s not found\n", name); exit(1); }
    p = t.find('{', p) + 1;
    std::vector<uint8_t> r;
    const char* s = t.c_str() + p;
    while (*s && *s != '}')
    {
        char* e;
        unsigned long v = strtoul(s, &e, 10);
        if (e != s) { r.push_back(uint8_t(v)); s = e; }
        else s++;
    }
    return r;
}

static size_t parseSize(const std::string& t, const char* name)
{
    size_t p = t.find(name);
    if (p == std::string::npos) { fprintf(stderr, "%s not found\n", name); exit(1); }
    return strtoull(t.c_str() + t.find('=', p) + 1, nullptr, 10);
}

static int extract(const char* cpp, const char* outDir)
{
    std::string t = readText(cpp);
    auto comp = parseArray(t, "g_compressedSpirvCache[]");
    size_t rawSize = parseSize(t, "g_spirvCacheDecompressedSize");
    std::vector<uint8_t> raw(rawSize);
    if (ZSTD_decompress(raw.data(), raw.size(), comp.data(), comp.size()) != rawSize) { fprintf(stderr, "zstd failed\n"); return 1; }

    fs::create_directories(outDir);
    // { 0xHASH, dxilOff, dxilSize, spirvOff, spirvSize, airOff, airSize, mask, "file" },
    size_t p = t.find("g_shaderCacheEntries[]"), count = 0;
    size_t end = t.find("};", p);
    while ((p = t.find("{ 0x", p + 1)) != std::string::npos && p < end)
    {
        uint64_t hash; uint32_t d0, d1, off, size;
        if (sscanf(t.c_str() + p, "{ 0x%" SCNx64 ", %u, %u, %u, %u", &hash, &d0, &d1, &off, &size) != 5) continue;

        std::vector<uint8_t> spv(smolv::GetDecodedBufferSize(raw.data() + off, size));
        if (!smolv::Decode(raw.data() + off, size, spv.data(), spv.size())) { fprintf(stderr, "smolv decode failed %" PRIX64 "\n", hash); return 1; }

        char name[64]; snprintf(name, sizeof(name), "%016" PRIX64 ".spv", hash);
        std::ofstream o(fs::path(outDir) / name, std::ios::binary);
        o.write(reinterpret_cast<const char*>(spv.data()), spv.size());
        count++;
    }
    printf("extracted %zu modules\n", count);
    return count ? 0 : 1;
}

static int pack(const char* inDir, const char* outCpp)
{
    struct Entry { uint64_t hash; uint32_t offset, size; };
    std::vector<Entry> entries;
    std::vector<uint8_t> blob;
    std::vector<std::pair<uint64_t, fs::path>> files;

    for (auto& e : fs::directory_iterator(inDir))
        if (e.path().extension() == ".dksh")
            files.emplace_back(strtoull(e.path().stem().string().c_str(), nullptr, 16), e.path());
    std::sort(files.begin(), files.end());

    for (auto& [hash, path] : files)
    {
        auto d = readBin(path);
        blob.resize((blob.size() + 15) & ~size_t(15)); // wrapper/DKSH are read in place
        entries.push_back({ hash, uint32_t(blob.size()), uint32_t(d.size()) });
        blob.insert(blob.end(), d.begin(), d.end());
    }

    std::vector<uint8_t> comp(ZSTD_compressBound(blob.size()));
    comp.resize(ZSTD_compress(comp.data(), comp.size(), blob.data(), blob.size(), ZSTD_maxCLevel()));

    FILE* f = fopen(outCpp, "wb");
    if (!f) return 1;
    fprintf(f, "#include \"dksh_cache.h\"\nconst DkshCacheEntry g_dkshCacheEntries[] = {\n");
    for (auto& e : entries)
        fprintf(f, "\t{ 0x%" PRIX64 ", %u, %u },\n", e.hash, e.offset, e.size);
    fprintf(f, "};\nconst size_t g_dkshCacheEntryCount = %zu;\n", entries.size());
    fprintf(f, "const uint8_t g_compressedDkshCache[] = {");
    for (auto b : comp) fprintf(f, "%u,", b);
    fprintf(f, "};\nconst size_t g_dkshCacheCompressedSize = %zu;\nconst size_t g_dkshCacheDecompressedSize = %zu;\n", comp.size(), blob.size());
    fclose(f);
    printf("packed %zu shaders, %zu -> %zu bytes\n", entries.size(), blob.size(), comp.size());
    return entries.empty() ? 1 : 0;
}

int main(int argc, char** argv)
{
    if (argc == 4 && !strcmp(argv[1], "extract")) return extract(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "pack")) return pack(argv[2], argv[3]);
    fprintf(stderr, "usage: dksh_pack extract <shader_cache.cpp> <outdir> | pack <indir> <out.cpp>\n");
    return 2;
}
