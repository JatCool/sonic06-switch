struct Call { uint32_t t,r1,r3,r4,r5; bool operator==(const Call&) const = default; };
static std::vector<Call> calls; static uint32_t seed, removeBits, nested, head; static bool bench, native; static uint64_t sink;
static void Unlink(uint8_t* base, uint32_t n) { uint32_t p = PPC_LOAD_U32(n), x = PPC_LOAD_U32(n + 4); PPC_STORE_U32(p + 4, x); PPC_STORE_U32(x, p); PPC_STORE_U32(n, 0); PPC_STORE_U32(n + 4, 0); }
static void Walk(PPCContext& c, uint8_t* base, bool nat, int mode) { (mode == 1 ? nat ? sub_82585A60 : __imp__sub_82585A60 : nat ? sub_82594BA8 : __imp__sub_82594BA8)(c, base); }
void TestCall(PPCContext& ctx, uint8_t* base, unsigned t) {
    const bool two = t == 2; const uint32_t obj = two ? ctx.r3.u32 : ctx.r4.u32;
    if (bench) { sink += PPC_LOAD_U32(obj + 52); return; }
    calls.push_back({t, ctx.r1.u32, ctx.r3.u32, ctx.r4.u32, two ? ctx.r5.u32 : 0});
    seed = seed * 1103515245 + 12345;
    if (nested && seed >> 24 == 7) { nested--; PPCContext c = ctx; c.r3.u64 = 0x300; c.r4.u64 = PPC_LOAD_U32(head + 4); c.r5.u64 = head; c.r6.u64 = uint64_t(2) << 32; c.r7.u64 = 5; auto r = removeBits; removeBits = 0; Walk(c, base, native, 2); removeBits = r; }
    if (removeBits && (seed >> 8 & 0xFFFF) < removeBits) { Unlink(base, PPC_LOAD_U32(obj + 4)); }
    ctx.r3.u64 = ctx.r4.u64 = ctx.r5.u64 = ctx.r6.u64 = ctx.r7.u64 = 0xDEADBEEFDEADBEEF; }
int main(int argc, char** argv) {
    const size_t S = 1 << 18; std::vector<uint8_t> a(S), b(S); std::mt19937 g(atoi(argv[1])); size_t total = 0, frames = 0, walks = 0; uint32_t w, f; uint64_t W = 0, F = 0;
    for (int it = 0; it < 200; it++) { // a "level": up to 40 lists, 30 frames; nodes are added and removed between and during walks
        uint8_t* base = a.data(); memset(base, 0, S); const int lists = 1 + g() % 40, cap = g() % 2 ? 24 : 1500 / lists; std::vector<std::vector<uint32_t>> dead(lists); uint32_t bump = 0x4000;
        auto H = [&](int l) { return 0x400u + l * 64; };
        auto add = [&](int l) { uint32_t n, obj; if (dead[l].size() && g() % 2) { n = dead[l].back(); dead[l].pop_back(); if (PPC_LOAD_U32(n + 4)) return; obj = PPC_LOAD_U32(n + 8); } else { if (bump + 128 > S) return; n = bump; obj = n + 32; bump += 128; PPC_STORE_U32(n + 8, obj); PPC_STORE_U32(obj + 4, n); }
            uint32_t at = g() % 3 ? PPC_LOAD_U32(H(l)) : H(l), x = PPC_LOAD_U32(at + 4); PPC_STORE_U32(n, at); PPC_STORE_U32(n + 4, x); PPC_STORE_U32(at + 4, n); PPC_STORE_U32(x, n); };
        for (int l = 0; l < lists; l++) { PPC_STORE_U32(H(l), H(l)); PPC_STORE_U32(H(l) + 4, H(l)); for (int i = g() % (cap + 1); i--;) add(l); }
        memcpy(b.data(), a.data(), S);
        for (int fr = 0; fr < 30; fr++, frames++) {
            for (int l = 0; l < lists; l++) for (int m = 0; m < 2; m++) { const int mode = 1 + g() % 2; walks++;
                PPCContext c{}; c.r1.u64 = 0x3800; c.r3.u64 = 0x200; c.r4.u64 = PPC_LOAD_U32(H(l) + 4); c.r5.u64 = H(l); c.r6.u64 = uint64_t(mode) << 32 | g(); c.r7.u64 = uint64_t(g()) << 32 | g(); PPCContext d = c;
                const uint32_t s = g(), rb = g() % 3 ? 0 : g() % 2 ? 300 : 20000, ne = g() % 4 == 0; head = H(l);
                calls.clear(); seed = s; removeBits = rb; nested = ne; native = false; Walk(c, a.data(), false, mode); auto first = calls;
                calls.clear(); seed = s; removeBits = rb; nested = ne; native = true; Walk(d, b.data(), true, mode); total += calls.size();
                memset(a.data() + 0x3000, 0, 0x900); memset(b.data() + 0x3000, 0, 0x900); // the recompiled code's stack
                if (first != calls || memcmp(a.data(), b.data(), S) || c.r1.u64 != d.r1.u64 || c.r3.u64 != d.r3.u64) { printf("MISMATCH level %d frame %d list %d mode %d\n", it, fr, l, mode); return 1; }
                if (first.size()) for (int k = g() % 3; k--;) add(l); memcpy(b.data(), a.data(), S); } } }
    SwitchTakeWalkStats(w, f); printf("OK %zu frames %zu walks %zu callbacks; long lists %u nodes, %u foretold\n", frames, walks, total, w, f);
    if (argc > 2) { bench = true; const size_t B = 512u << 20; std::vector<uint8_t> m(B); uint8_t* base = m.data(); const int n = 300000; std::vector<uint32_t> at(n); for (int i = 0; i < n; i++) at[i] = 0x1000 + i * 1600; std::shuffle(at.begin(), at.end(), g);
        head = 0x400; uint32_t p = head; for (int i = 0; i < n; i++) { PPC_STORE_U32(p + 4, at[i]); PPC_STORE_U32(at[i], p); PPC_STORE_U32(at[i] + 8, at[i] + 512); p = at[i]; } PPC_STORE_U32(p + 4, head);
        for (int nat = 0; nat < 2; nat++) for (int r = 0; r < 3; r++) { PPCContext c{}; c.r1.u64 = 0x300; c.r3.u64 = 0x200; c.r4.u64 = PPC_LOAD_U32(head + 4); c.r5.u64 = head; c.r6.u64 = 1ull << 32; auto t = std::chrono::steady_clock::now(); Walk(c, base, nat, 1); printf("%s pass %d: %.1f ns a node\n", nat ? "native" : "original", r, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t).count() / n); } printf("%d\n", int(sink & 1)); }
}
