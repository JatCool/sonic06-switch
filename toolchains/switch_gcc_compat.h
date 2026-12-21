// Force-included in the Switch build: devkitA64 is GCC, but XenonRecomp's generated code uses clang builtins.
#pragma once

#if defined(__GNUC__) && !defined(__clang__)

#ifdef __cplusplus
#include <cstdint>
#define MARATHON_COMPAT_INLINE static constexpr inline
#else
#include <stdint.h>
#define MARATHON_COMPAT_INLINE static inline
#endif

MARATHON_COMPAT_INLINE uint64_t MarathonCompatRotl64(uint64_t x, unsigned n)
{
    return (x << (n & 63)) | (x >> ((64 - (n & 63)) & 63)); // single return: C++11 constexpr
}

MARATHON_COMPAT_INLINE uint32_t MarathonCompatRotl32(uint32_t x, unsigned n)
{
    return (x << (n & 31)) | (x >> ((32 - (n & 31)) & 31));
}

#define __builtin_rotateleft64(x, n) MarathonCompatRotl64((x), (n))
#define __builtin_rotateleft32(x, n) MarathonCompatRotl32((x), (n))
#define __builtin_debugtrap() __builtin_trap()
#define __builtin_assume(x) do { if (!(x)) __builtin_unreachable(); } while (0)

// shortcut: GCC ignores [[clang::musttail]] (warning only) and relies on -O2 sibling calls; switch the
// generator to [[gnu::musttail]] (GCC 15+) if deep guest call chains overflow the stack.

#if __cplusplus >= 201703L // the header is also force-included into C++11 thirdparty code
static_assert(MarathonCompatRotl64(0x8000000000000001ull, 1) == 0x3ull);
static_assert(MarathonCompatRotl64(0x1234ull, 0) == 0x1234ull);
static_assert(MarathonCompatRotl32(0x80000001u, 4) == 0x18u);
static_assert(MarathonCompatRotl32(0xABCDu, 32) == 0xABCDu);
#endif

#endif
