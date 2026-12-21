// newlib (devkitA64) has no <sys/mman.h>. Only XenonUtils' MemoryMappedFile needs it on Switch
// (read-only MAP_PRIVATE file views), so mmap reads the file into a heap buffer; guest memory
// uses libnx virtmem instead (kernel/memory.cpp).
// shortcut: whole-file copy in RAM; fine for the small files mapped at runtime, not for disc images.
#pragma once

#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_FAILED ((void*)-1)

static inline void* mmap(void* addr, size_t len, int prot, int flags, int fd, off_t off)
{
    (void)addr; (void)prot; (void)flags;
    char* buf = (char*)malloc(len ? len : 1);
    if (!buf || lseek(fd, off, SEEK_SET) < 0)
        return free(buf), MAP_FAILED;

    for (size_t done = 0; done < len;)
    {
        ssize_t n = read(fd, buf + done, len - done);
        if (n <= 0)
            return free(buf), MAP_FAILED;
        done += (size_t)n;
    }

    return buf;
}

static inline int munmap(void* addr, size_t len)
{
    (void)len;
    free(addr);
    return 0;
}
