
int main(int argc, char** argv)
{
    uint8_t* mem = (uint8_t*)VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_READWRITE); uint8_t* base = mem; VirtualAlloc(mem, 0x40000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(mem + 0x82000000, 0x1200000, MEM_COMMIT, PAGE_READWRITE); FILE* f = fopen("../dump/image.bin", "rb"); if (!f) return 9; fread(mem + 0x82000000, 1, 0x1200000, f); fclose(f);
    const int count = atoi(argv[1]); std::mt19937 g(atoi(argv[2])); int bad = 0; size_t fast = 0, turned = 0, damped = 0, still = 0, nan = 0;
    auto u = [&](float a, float b) { return a + (b - a) * float(g() >> 8) / 16777216.0f; };
    auto put = [&](uint32_t a, float v) { uint32_t x; memcpy(&x, &v, 4); PPC_STORE_U32(a, x); }; auto get = [&](uint32_t a) { uint32_t x = PPC_LOAD_U32(a); float v; memcpy(&v, &x, 4); return v; };
    const uint32_t body = 0x10000, info = 0x11000, gravity = 0x11100; PPCContext c{}; c.fpscr.loadFromHost();
    for (int it = 0; it < count && bad < 5; it++)
    {
        const int mode = g() % 8; for (int i = 0; i < 128; i++) put(body + i * 4, u(-100, 100));
        const float scale = std::pow(10.0f, u(-3, 2)), spin = std::pow(10.0f, u(-4, 2)); float q[4], l = 0; for (auto& x : q) { x = u(-1, 1); l += x * x; } for (auto& x : q) x /= std::sqrt(l);
        if (mode == 1) { q[0] = q[1] = q[2] = 0; q[3] = 1; }
        for (int i = 0; i < 4; i++) { put(body + 128 + i * 4, q[i]); put(body + 208 + i * 4, mode == 2 ? 0 : u(-1, 1) * scale); put(body + 224 + i * 4, mode == 2 || mode == 3 ? 0 : u(-1, 1) * spin); put(gravity + i * 4, mode == 2 || i == 3 ? 0 : i == 1 ? -9.8f / 120 : 0); }
        put(body + 180, mode == 4 ? u(0, 1) : 200); put(body + 184, g() % 3 ? u(1, 200) : 1000); put(body + 200, mode == 5 ? u(0, 300) : u(0, 1)); put(body + 204, mode == 5 ? u(0, 300) : u(0, 1));
        const float step = g() % 4 ? 1.0f / 120 : u(0.001f, 0.1f); put(info, u(0, 1000)); put(info + 4, 0); put(info + 8, step); put(info + 12, 1 / step);
        if (mode == 6 && g() % 16 == 0) PPC_STORE_U32(body + 80 + 4 * (g() % 40), g() % 2 ? 0x7FC00000 : 0x7F800000);
        damped += 1 - get(body + 200) * step <= 0; still += mode == 2;
        uint8_t start[0x2000], first[0x2000]; memcpy(start, mem + 0x10000, 0x2000);
        auto call = [&](PPCFunc* fn) { c.r1.u64 = 0x30000; c.r3.u64 = body; c.r4.u64 = info; c.r5.u64 = gravity; fn(c, mem); };
        call(sub_82848100_o); memcpy(first, mem + 0x10000, 0x2000); memcpy(mem + 0x10000, start, 0x2000); call(sub_82848100_n);
        turned += get(body + 172) > 2.8f; fast += get(body + 180) < 1.01f;
        for (int i = 0; i < 0x2000; i += 4) { uint32_t a, b; memcpy(&a, first + i, 4); memcpy(&b, mem + 0x10000 + i, 4); a = __builtin_bswap32(a); b = __builtin_bswap32(b);
            const bool an = (a & 0x7FFFFFFF) > 0x7F800000, bn = (b & 0x7FFFFFFF) > 0x7F800000; if (an && bn) { nan++; continue; } if (a != b && bad++ < 5) printf("case %d mode %d: +%d is %08X, not %08X\n", it, mode, i, b, a); }
    }
    printf("%s: %d bodies; speed limit %zu, turn limit %zu, fully damped %zu, at rest %zu, NaN words %zu\n", bad ? "BAD" : "ok", count, fast, turned, damped, still, nan); return bad != 0;
}
