#include <algorithm>
#include <atomic>
#include <mutex>
#include <chrono>
#define __builtin_assume(x) ((void)0)
#define __builtin_rotateleft64(x,n) (((x)<<((n)&63))|((x)>>((64-(n))&63)))
#define __builtin_rotateleft32(x,n) (((x)<<((n)&31))|((x)>>((32-(n))&31)))
#include <vector>
#include <initializer_list>
#include <random>
#include <cstdio>
#include <cstring>
struct PPCContext; void TestCall(PPCContext& ctx, uint8_t* base, unsigned target);
#define PPC_CALL_INDIRECT_FUNC(x) TestCall(ctx, base, x)
#include "../gen42/off/ppc_recomp_shared.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
extern "C" char _start[1];
#include "guard.inc"
char _start[1];
static int logged; static uint32_t splitCount;
void SwitchLogGuestMemory(uint8_t*, const char*, uint32_t) { logged++; }
void SwitchHostStack(uint32_t* f, uint32_t n) { for (uint32_t i = 0; i < n; i++) f[i] = 0x100 + i; }
PPC_FUNC_IMPL(__imp__sub_828434F8) {}
PPC_FUNC_IMPL(__imp__sub_82841F50) { splitCount = PPC_LOAD_U32(ctx.r3.u32 + 60); }
int main() {
    uint8_t* mem = (uint8_t*)VirtualAlloc(nullptr, 1 << 24, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t* base = mem - 0x40000000ull;
    const uint32_t W = 0x40000100, A = 0x40001000, D = 0x40002000; const int N = 6;
    auto I = [](int i) { return 0x40010000u + i * 0x100; }; auto B = [](int i, int b) { return 0x40100000u + (i * 16 + b) * 0x300; };
    auto build = [&] { memset(mem, 0, 1 << 24);
        PPC_STORE_U32(W + 56, A); PPC_STORE_U32(W + 60, N); PPC_STORE_U32(W + 80, D); PPC_STORE_U32(W + 84, 3);
        PPC_STORE_U32(D, I(5)); PPC_STORE_U32(D + 4, I(2)); PPC_STORE_U32(D + 8, 0);
        for (int i = 0; i < N; i++) { PPC_STORE_U32(A + i * 4, I(i)); PPC_STORE_U32(I(i), 0x8207D818); PPC_STORE_U32(I(i) + 28, W); PPC_STORE_U16(I(i) + 32, i);
            PPC_STORE_U32(I(i) + 60, 0x40050000 + i * 64); PPC_STORE_U32(I(i) + 64, i);
            for (int b = 0; b < i; b++) { PPC_STORE_U32(0x40050000 + i * 64 + b * 4, B(i, b)); PPC_STORE_U32(B(i, b), 0x82071111); PPC_STORE_U32(B(i, b) + 88, B(i, b) + 0xE0); PPC_STORE_U32(B(i, b) + 0xE0, 0x82072222); PPC_STORE_U32(B(i, b) + 92, I(i)); PPC_STORE_U16(B(i, b) + 148, b); } } };
    auto list = [&](std::initializer_list<int> want) { assert(PPC_LOAD_U32(W + 60) == want.size()); uint32_t k = 0; for (int i : want) { assert(PPC_LOAD_U32(A + k * 4) == I(i)); assert(PPC_LOAD_U16(I(i) + 32) == k); k++; } };
    // healthy: nothing changes, nothing is logged
    build(); static uint8_t copy[1 << 24]; memcpy(copy, mem, 1 << 24);
    SwitchCheckHavokWorld(base, W, "healthy", true); assert(!memcmp(copy, mem, 1 << 24) && !logged);
    // run49: a pointer in place of the number of bodies; seen before splitting
    PPC_STORE_U32(I(2) + 64, 0x40AF7000); PPCContext c{}; c.r3.u64 = W; sub_82841F50(c, base); assert(splitCount == 5 && logged == 1); list({0, 1, 5, 3, 4}); assert(PPC_LOAD_U32(D + 4) == 0 && PPC_LOAD_U32(D) == I(5));
    // the last one, freed (another vtable), and the same address twice in a row; the log names who destroyed it
    build(); c.r3.u64 = I(5); sub_828434F8(c, base); PPC_STORE_U32(I(5), 0); PPC_STORE_U32(I(4) + 28, 0); SwitchCheckHavokWorld(base, W, "last two", true); list({0, 1, 2, 3}); assert(PPC_LOAD_U32(D) == 0);
    // all of them, also pointers outside the heap
    build(); for (int i = 0; i < N; i++) PPC_STORE_U32(A + i * 4, i & 1 ? 0 : 0xA0000000 + i); SwitchCheckHavokWorld(base, W, "all", true); assert(PPC_LOAD_U32(W + 60) == 0);
    // damaged bodies are only reported
    build(); PPC_STORE_U32(B(3, 1) + 92, 0); PPC_STORE_U32(B(4, 2) + 0xE0, 0x43D6E7AE); memcpy(copy, mem, 1 << 24); logged = 0; SwitchCheckHavokWorld(base, W, "bodies", true); assert(logged == 6 && !memcmp(copy, mem, 1 << 24));
    logged = 0; SwitchCheckHavokWorld(base, W, "bodies off", false); assert(!logged);
    puts("ok"); }
