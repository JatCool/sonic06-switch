static uint8_t* mem; static std::map<uint32_t, uint32_t> res; static std::vector<bool> committed(0x8000);
static void Commit(uint32_t b, uint32_t e, bool c) { for (uint32_t p = b >> 16; p < e >> 16; p++) { if (committed[p] == c) continue; committed[p] = c;
    // decommitted memory keeps being mapped on the console; here touching it faults, to show use after decommit
    DWORD o; if (c) { VirtualAlloc(mem + (size_t(p) << 16), 65536, MEM_COMMIT, PAGE_READWRITE); memset(mem + (size_t(p) << 16), 0, 65536); } else VirtualFree(mem + (size_t(p) << 16), 65536, MEM_DECOMMIT); } }
PPC_FUNC(__imp__NtAllocateVirtualMemory) { uint32_t a = PPC_LOAD_U32(ctx.r3.u32), s = PPC_LOAD_U32(ctx.r4.u32), t = ctx.r5.u32; uint32_t b = a & ~0xFFFF, e = (a + s + 0xFFFF) & ~0xFFFF, n = e - b;
    if (!n) { ctx.r3.u64 = 0xC000000D; return; }
    if (!b) { b = 0x40000000; for (auto& r : res) { if (r.first - b >= n) break; b = r.first + r.second; } if (0x70000000 - b < n) { ctx.r3.u64 = 0xC0000017; return; } res[b] = n; e = b + n; }
    else { auto r = res.upper_bound(b); if (r == res.begin() || e > std::prev(r)->first + std::prev(r)->second) { ctx.r3.u64 = 0xC0000018; return; } }
    if (t & 0x1000) Commit(b, e, true); PPC_STORE_U32(ctx.r3.u32, b); PPC_STORE_U32(ctx.r4.u32, n); ctx.r3.u64 = 0; }
PPC_FUNC(__imp__NtFreeVirtualMemory) { uint32_t a = PPC_LOAD_U32(ctx.r3.u32), s = PPC_LOAD_U32(ctx.r4.u32), t = ctx.r5.u32; auto r = res.upper_bound(a); if (r == res.begin()) { ctx.r3.u64 = 0xC00000A0; return; } --r;
    uint32_t b = r->first, e = b + r->second; if (a >= e) { ctx.r3.u64 = 0xC00000A0; return; }
    if (t & 0x8000) res.erase(r); else { b = a & ~0xFFFF; if (s) e = std::min<uint64_t>((uint64_t(a) + s + 0xFFFF) & ~0xFFFFull, e); }
    Commit(b, e, false); PPC_STORE_U32(ctx.r3.u32, b); PPC_STORE_U32(ctx.r4.u32, e - b); ctx.r3.u64 = 0; }
PPC_FUNC(__imp__RtlEnterCriticalSection) {} PPC_FUNC(__imp__RtlLeaveCriticalSection) {} PPC_FUNC(__imp__RtlInitializeCriticalSection) {}
PPC_FUNC(__imp__KeGetCurrentProcessType) { ctx.r3.u64 = 1; }
#define DIE(n) PPC_FUNC(n) { puts(#n); exit(4); }
DIE(__imp__KeBugCheckEx) DIE(__imp__RtlRaiseException) DIE(__imp__RtlCompareMemoryUlong) DIE(__imp__NtQueryVirtualMemory)
static uint32_t L(uint32_t a) { uint8_t* base = mem; return PPC_LOAD_U32(a); }
static size_t maxUcr, ucrSeen;
static const char* Check(uint32_t heap) { for (int i = 0; i < 64; i++) { uint32_t seg = L(heap + 96 + i * 4); if (!seg) continue; size_t n = 0; uint32_t last = 0;
        for (uint32_t u = L(seg + 56); u; u = L(u)) { if (++n > 5000) return "UCR CYCLE"; if (u < 0x40000000 || u >= 0x70000000 || !committed[u >> 16]) return "UCR pointer"; uint32_t a = L(u + 4), s = L(u + 8); if (a < last) return "UCR order"; if (!s) return "UCR empty"; last = a + s; for (uint32_t p = a >> 16; p < (a + s) >> 16; p++) if (committed[p]) return "UCR page committed"; }
        if (n != L(seg + 52)) return "UCR count"; if (n > maxUcr) maxUcr = n; ucrSeen += n; }
    size_t n = 0; for (uint32_t u = L(heap + 76); u; u = L(u)) if (++n > 100000 || u < 0x40000000 || u >= 0x70000000) return "UNUSED CYCLE"; return nullptr; }
int main(int argc, char** argv) { mem = (uint8_t*)VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_READWRITE); uint8_t* base = mem; VirtualAlloc(mem + 0x10000, 0x100000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(mem + 0x82000000, 0x1200000, MEM_COMMIT, PAGE_READWRITE); FILE* f = fopen("../dump/image.bin", "rb"); if (!f) return 9; size_t got = fread(mem + 0x82000000, 1, 0x1200000, f); fclose(f);
    PPCContext c{}; c.fpscr.loadFromHost(); auto call = [&](PPCFunc* fn, uint32_t a, uint32_t b, uint32_t d, uint32_t e = 0) { c.r1.u64 = 0x100000; c.r13.u64 = 0x20000; c.r3.u64 = a; c.r4.u64 = b; c.r5.u64 = d; c.r6.u64 = e; c.r7.u64 = 0; c.r8.u64 = 0; fn(c, mem); return c.r3.u32; };
    std::mt19937 g(atoi(argv[1])); uint32_t heap = call(sub_82535588, HEAP_FLAGS, 0, HEAP_RESERVE, HEAP_COMMIT); printf("image %zx heap %x flags %x decommit block %x total %x lock %x\n", got, heap, L(heap + 20), L(heap + 40), L(heap + 44), L(heap + 1408)); if (!heap) return 5;
    struct B { uint32_t p, n; uint8_t t; }; std::vector<B> live; size_t ops = 0, bytes = 0, fails = 0; auto t0 = std::chrono::steady_clock::now(); size_t limit = 200u << 20;
    auto verify = [&](B& b) { return mem[b.p] == b.t && mem[b.p + b.n - 1] == b.t; };
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 25) { bool grow = (ops / 20000) % 2 == 0 ? g() % 100 < 58 : g() % 100 < 42;
        if (live.empty() || (grow && bytes < limit)) { uint32_t k = g() % 100, n = k < 70 ? 1 + g() % 600 : k < 92 ? 1 + g() % 20000 : k < 99 ? 1 + g() % 400000 : 1 + g() % 3000000; uint32_t p = call(sub_82535B38, heap, 0, n); if (!p) { fails++; limit = bytes; } else { uint8_t t = g(); mem[p] = t; mem[p + n - 1] = t; live.push_back({p, n, t}); bytes += n; } }
        else { size_t i = g() % live.size(); if (g() % 3 == 0) i = live.size() - 1; B b = live[i]; if (!verify(b)) { printf("BLOCK OVERWRITTEN %x\n", b.p); return 1; } live[i] = live.back(); live.pop_back(); bytes -= b.n; call(sub_82536420, heap, 0, b.p); }
        if (!(++ops & 7)) if (const char* e = Check(heap)) { printf("%s after %zu ops\n", e, ops); return 1; } }
    printf("OK %zu ops, %zu live, most uncommitted ranges %zu, seen %zu, failed allocs %zu\n", ops, live.size(), maxUcr, ucrSeen, fails); }
