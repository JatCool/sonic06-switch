// Only in the build that records a profile for the compiler (MARATHON_SWITCH_PGO=generate): GCC counts every branch of
// the game's code, and this writes the counters to pgo.bin on ZL+ZR+L+R. MarathonRecompLib/CMakeLists.txt feeds it back.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C"
{
#include <gcov.h> // has no guard for C++
}

namespace
{
    constexpr uint32_t MaxFiles = 256;
    const gcov_info* s_files[MaxFiles]; // filled by constructors: no constructor of its own
    uint32_t s_fileCount;

    struct Writer
    {
        FILE* file;
        bool ok = true;
        std::vector<void*> blocks;
    };

    void Write(const void* data, unsigned size, void* writer)
    {
        auto& w = *static_cast<Writer*>(writer);
        w.ok &= fwrite(data, 1, size, w.file) == size;
    }

    void* Allocate(unsigned size, void* writer)
    {
        return static_cast<Writer*>(writer)->blocks.emplace_back(malloc(size));
    }

    void Name(const char* path, void* writer)
    {
        const char* name = path; // without the folders of the computer that built it
        for (const char* c = path; *c != 0; c++)
            if (*c == '/' || *c == '\\')
                name = c + 1;
        __gcov_filename_to_gcfn(name, Write, writer);
    }
}

// Called by every instrumented file at the start and the end, in place of libgcov's own (it writes .gcda files by the
// paths of the computer that built them).
extern "C" void __gcov_init(gcov_info* info)
{
    if (s_fileCount < MaxFiles)
        s_files[s_fileCount++] = info;
}

extern "C" void __gcov_exit()
{
}

// Only its address is used (it marks the kind of counters); libgcov's own would bring the rest of it in.
extern "C" void __gcov_merge_add(int64_t*, unsigned)
{
}

bool SwitchWritePgo(const char* path)
{
    Writer writer{ fopen(path, "wb") };
    if (writer.file == nullptr)
        return false;

    static char s_buffer[1 << 20];
    setvbuf(writer.file, s_buffer, _IOFBF, sizeof(s_buffer)); // the data comes four bytes at a time
    for (uint32_t i = 0; i < s_fileCount; i++)
        __gcov_info_to_gcda(s_files[i], Name, Write, Allocate, &writer);

    writer.ok &= fclose(writer.file) == 0;
    for (void* block : writer.blocks)
        free(block);
    fprintf(stderr, "pgo: %u files, %s\n", s_fileCount, writer.ok ? "written" : "FAILED");
    return writer.ok && s_fileCount != 0;
}
