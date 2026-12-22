
static uint8_t* mem; static uint8_t snap[0x20000]; static bool native; static size_t calls, code_[64];
static void SF(uint32_t a, float f) { uint8_t* base = mem; uint32_t x; memcpy(&x, &f, 4); PPC_STORE_U32(a, x); }
void TestCall(PPCContext& ctx, uint8_t* base, unsigned t) {
    calls++;
    switch (t) { // vtable +36 of the shapes: hull, triangle, and a sphere (its center)
    case 1: native ? sub_82ABA848_n(ctx, base) : sub_82ABA848_o(ctx, base); break;
    case 2: native ? sub_82ABDA58_n(ctx, base) : sub_82ABDA58_o(ctx, base); break;
    case 3: for (int i = 0; i < 4; i++) PPC_STORE_U32(ctx.r5.u32 + i * 4, i == 3 ? 0x3F000000 : 0); break;
    default: printf("indirect %x\n", t); exit(3); }
    // a call may clobber every volatile register
    for (auto* r : { &ctx.r0, &ctx.r4, &ctx.r5, &ctx.r6, &ctx.r7, &ctx.r8, &ctx.r9, &ctx.r10 }) r->u64 = 0xDEAD0000BEEF0000ull; }
int main(int argc, char** argv) {
    mem = (uint8_t*)VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_READWRITE); uint8_t* base = mem;
    VirtualAlloc(mem + 0x10000, 0x100000, MEM_COMMIT, PAGE_READWRITE); VirtualAlloc(mem + 0x82000000, 0x1200000, MEM_COMMIT, PAGE_READWRITE);
    FILE* f = fopen("../dump/image.bin", "rb"); fread(mem + 0x82000000, 1, 0x1200000, f); fclose(f);
    int N = atoi(argv[1]); std::mt19937 g(atoi(argv[2])); int flush = argc > 3 ? atoi(argv[3]) : 1;
    auto u = [&](float a, float b) { return a + (b - a) * float(g() >> 8) / 16777216.0f; };
    size_t bad = 0, ret[8]{}, leafBad[4]{}, iters = 0; size_t sizes[64]{};
    for (int it = 0; it < N && bad < 5; it++) {
        memset(mem + 0x20000, 0, 0x8000); int mode = g() % 6;
        // shapes: vtable, +48 blocks, +52 count / triangle points at +16
        const uint32_t S[2] = { 0x20000, 0x20100 }, V[2] = { 0x21000, 0x22000 }, C = 0x23000, T = 0x24000, O = 0x25000;
        for (int k = 1; k < 4; k++) PPC_STORE_U32(0x26000 + k * 256 + 36, k);
        float first[2][4]{}; const float size = g() % 3 ? 1.0f : std::pow(10.0f, u(-4, 3));
        for (int s = 0; s < 2; s++) {
            int kind = g() % 5; kind = kind < 3 ? 1 : kind == 3 ? 2 : s ? 3 : 2; PPC_STORE_U32(S[s], 0x26000 + kind * 256);
            bool grid = mode == 1 || mode == 2; int blocks = grid ? 2 : 1 + g() % 4; float h[3]; for (auto& x : h) x = mode == 2 ? 0.5f : 0.25f * (1 + g() % 8);
            for (int i = 0; i < blocks * 4; i++) { float p[3]; for (int k = 0; k < 3; k++) p[k] = grid ? (i >> k & 1 ? h[k] : -h[k]) : mode == 3 ? 0.5f * (int(g() % 5) - 2) : mode == 4 && g() % 3 == 0 ? u(-1, 1) * std::pow(10.0f, -float(g() % 44)) : u(-2, 2);
                for (auto& c : p) c *= size;
                if (kind == 1) for (int k = 0; k < 3; k++) SF(V[s] + (i >> 2) * 48 + k * 16 + (i & 3) * 4, p[k]);
                if (kind == 2 && i < 3) for (int k = 0; k < 3; k++) SF(S[s] + 16 + i * 16 + k * 4, p[k]);
                if (i == 0) for (int k = 0; k < 3; k++) first[s][k] = kind == 3 ? 0 : p[k]; }
            if (kind == 1) { PPC_STORE_U32(S[s] + 48, V[s]); PPC_STORE_U32(S[s] + 52, blocks); } }
        // random rotation (or exact quarter turns) and offset
        float m[4][4]{}; { float a = mode == 1 || mode == 2 || mode == 3 ? float(g() % 4) : u(0, 6.28f), c = std::cos(a), s = std::sin(a); if (mode >= 1 && mode <= 3) { c = a == 0 ? 1 : a == 2 ? -1 : 0; s = a == 1 ? 1 : a == 3 ? -1 : 0; } int x = g() % 3, y = (x + 1) % 3, z = (x + 2) % 3; m[x][x] = c; m[x][y] = s; m[y][x] = -s; m[y][y] = c; m[z][z] = 1;
            if (mode == 0 || mode == 5) { float b = u(0, 6.28f), cb = std::cos(b), sb = std::sin(b); for (int k = 0; k < 3; k++) { float p = m[1][k], q = m[2][k]; m[1][k] = cb * p + sb * q; m[2][k] = cb * q - sb * p; } }
            float r = mode == 5 ? 40.0f : 4.0f; for (int k = 0; k < 3; k++) m[3][k] = mode == 2 || mode == 3 ? 0.5f * (int(g() % 9) - 4) : u(-r, r); for (int k = 0; k < 3; k++) m[3][k] *= size; }
        for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) SF(T + i * 16 + k * 4, m[i][k]);
        for (int i = 0; i < 0x200; i += 4) PPC_STORE_U32(C + i, g()); // whatever was on the stack, but the arrays hold numbers
        for (int i = 32; i < 368; i += 4) SF(C + i, u(-3, 3));
        PPC_STORE_U32(C, 1); PPC_STORE_U32(C + 4, 1); PPC_STORE_U32(C + 8, 4); PPC_STORE_U32(C + 12, 4);
        PPC_STORE_U8(C + 16, g() % 2); PPC_STORE_U32(C + 20, g() % 2); PPC_STORE_U32(C + 372, g() % 4);
        for (int s = 0; s < 2; s++) for (int k = 0; k < 4; k++) SF(C + (s ? 224 : 32) + k * 4, k == 3 ? 0.5f : first[s][k]);
        // warm start: simplices of 1-3 distinct supports, as the agent restores them from its cache
        native = false; PPCContext x{}; x.fpscr.loadFromHost(); x.r1.u64 = 0x100000;
        for (int s = 0; s < 2; s++) { int n = 1 + g() % 3; if (g() % 2) n = 1; int have = 0; for (int i = 0; i < n * 3 && have < n; i++) { uint32_t at = C + (s ? 224 : 32) + have * 16; for (int k = 0; k < 4; k++) SF(0x25100 + k * 4, k < 3 ? u(-1, 1) : 0); x.r3.u64 = S[s]; x.r4.u64 = 0x25100; x.r5.u64 = at; TestCall(x, mem, PPC_LOAD_U32(PPC_LOAD_U32(S[s]) + 36)); bool dup = false; for (int j = 0; j < have; j++) dup |= !memcmp(mem + at, mem + C + (s ? 224 : 32) + j * 16, 12); have += !dup; } PPC_STORE_U32(C + s * 4, have); }
        for (int s = 0; s < 2; s++) { int n = PPC_LOAD_U32(C + s * 4); if (g() % 3 == 0) PPC_STORE_U32(C + 8 + s * 4, n + g() % 2); uint32_t at = C + (s ? 224 : 32); if (n == 3 && g() % 4 == 0) memcpy(mem + at + 32, mem + at + 16 * (g() % 2), 16); } // limits, degenerate triangles
        x.fpscr.setcsr(0x1F80); sizes[PPC_LOAD_U32(C) * 8 + PPC_LOAD_U32(C + 4)]++;
        memcpy(snap, mem + 0x20000, 0x8000); static uint8_t resA[0x8000]; uint32_t rA = 0; size_t c0 = 0;
        for (int w = 0; w < 2; w++) { native = w; memcpy(mem + 0x20000, snap, 0x8000); calls = 0; PPCContext c{}; c.fpscr.loadFromHost(); if (flush) { c.fpscr.csr |= 0x8040; c.fpscr.setcsr(c.fpscr.csr); }
            c.r1.u64 = 0x100000; c.r3.u64 = C; c.r4.u64 = S[0]; c.r5.u64 = S[1]; c.r6.u64 = T; c.r7.u64 = O;
            w ? sub_8287E970_n(c, mem) : sub_8287E970_o(c, mem);
            // the leaves on their own
            uint32_t region[3]; for (int k = 0; k < 3; k++) { memcpy(mem + 0x27000 + k * 0x200, mem + C, 0x180); PPCContext d{}; d.fpscr.csr = c.fpscr.csr; d.r1.u64 = 0xF0000; d.r3.u64 = 0x27000 + k * 0x200; d.r4.u64 = 0x27000 + k * 0x200 + (k == 1 ? 160 : 32); d.r5.u64 = 0x27000 + k * 0x200 + (k == 1 ? 32 : 160); d.r6.s64 = k == 0 ? 8 : k == 1 ? -8 : 0; w ? sub_8287D378_n(d, mem) : sub_8287D378_o(d, mem); region[k] = d.r3.u32; PPC_STORE_U32(0x27000 + 0x7F0 + k * 4, region[k]); }
            { PPCContext d{}; d.fpscr.csr = c.fpscr.csr; d.r1.u64 = 0xF0000; d.r3.u64 = 0x27800; d.r4.u64 = T; d.r5.u64 = C + 32; w ? sub_8282CC60_n(d, mem) : sub_8282CC60_o(d, mem); }
            simde_mm_setcsr(0x1F80);
            if (!w) { memcpy(resA, mem + 0x20000, 0x8000); rA = c.r3.u32; c0 = calls; iters += calls; ret[rA & 7]++; }
            else if (rA != c.r3.u32 || c0 != calls || c.r1.u32 != 0x100000 || memcmp(resA, mem + 0x20000, 0x8000)) { bad++; printf("DIFF case %d mode %d ret %u/%u calls %zu/%zu", it, mode, rA, c.r3.u32, c0, calls); int n = 0; for (int i = 0; i < 0x8000 && n < 8; i += 4) if (memcmp(resA + i, mem + 0x20000 + i, 4)) { uint32_t p, q; memcpy(&p, resA + i, 4); memcpy(&q, mem + 0x20000 + i, 4); printf(" [%x] %08x/%08x", 0x20000 + i, __builtin_bswap32(p), __builtin_bswap32(q)); n++; } puts(""); } } }
    printf("%d cases seed %s flush %d: %zu different; ret 0:%zu 4:%zu; %.1f supports per case; fallbacks %zu; start sizes", N, argv[2], flush, bad, ret[0], ret[4], double(iters) / N, fallbacks); for (int i = 0; i < 64; i++) if (sizes[i]) printf(" %d/%d:%zu", i >> 3, i & 7, sizes[i]); puts(""); return bad != 0; }
