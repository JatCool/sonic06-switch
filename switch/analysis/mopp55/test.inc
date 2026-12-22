
// The game's array growth: room for twice as many, only the capacity matters here.
static size_t s_grown; PPC_FUNC(sub_82828368) { s_grown++; const uint32_t a = ctx.r3.u32 + 8; PPC_STORE_U32(a, (PPC_LOAD_U32(a) & 0xC0000000) | ((PPC_LOAD_U32(a) & 0x3FFFFFFF) * 2 + 1)); }
PPC_FUNC(sub_82899DE0) { ctx.r3.u64 = 1; } // the key is good
PPC_FUNC(sub_8282C960) { puts("unknown command"); exit(4); } PPC_FUNC(sub_8282C818) {} PPC_FUNC(sub_8282C9E0) {}
PPC_FUNC(sub_826DF680) { memmove(base + ctx.r3.u32, base + ctx.r4.u32, ctx.r5.u32); } // memcpy

int main(int argc, char** argv)
{
    uint8_t* base = (uint8_t*)VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_READWRITE); VirtualAlloc(base, 0x400000, MEM_COMMIT, PAGE_READWRITE); VirtualAlloc(base + 0x82000000, 0x1200000, MEM_COMMIT, PAGE_READWRITE);
    const int count = atoi(argv[1]); std::mt19937 g(atoi(argv[2])); size_t keys = 0, ops[256]{}, visited = 0, empty = 0; PPCContext c{};
    const uint32_t self = 0x10000, results = 0x10100, state = 0x10200, code = 0x100000, data = 0x200000, stack = 0x80000;
    std::vector<uint8_t> t; auto r = [&](int n) { return int(g() % n); };
    // A random tree; every jump lands on a command. Splits put the far child right after the near one.
    std::function<std::vector<uint8_t>(int)> tree = [&](int depth) -> std::vector<uint8_t>
    {
        std::vector<uint8_t> v; auto put = [&](std::initializer_list<int> l) { for (int x : l) v.push_back(uint8_t(x)); }; auto add = [&](const std::vector<uint8_t>& x) { v.insert(v.end(), x.begin(), x.end()); };
        const int kind = depth <= 0 ? 0 : r(20);
        if (kind == 0) { const int op = r(12) ? 48 + r(32) : 80 + r(5); if (op == 84) put({ 0 }); else { put({ op }); for (int i = op - 79; i > 0; i--) put({ r(256) }); } return v; }
        if (kind == 1) { put({ 1 + r(4), r(256), r(256), r(256) }); add(tree(depth - 1)); return v; }
        if (kind == 2) { const int skip = r(9), op = 5 + r(3); put({ op }); for (int i = op - 5; i > 0; i--) put({ 0 }); put({ skip }); for (int i = 0; i < skip; i++) put({ 255 }); add(tree(depth - 1)); return v; }
        if (kind == 3) { const int op = 9 + r(3); put({ op, r(256) }); if (op > 9) put({ r(256) }); if (op > 10) put({ r(256), r(256) }); add(tree(depth - 1)); return v; }
        if (kind == 4) { const int op = 96 + r(12); put({ op, r(256) }); if (op > 99) put({ r(256) }); if (op > 103) put({ r(256), r(256) }); add(tree(depth - 1)); return v; }
        if (kind == 5) { put({ 38 + r(3), r(120), 100 + r(156) }); add(tree(depth - 1)); return v; }
        if (kind == 6) { put({ 41 + r(3), r(90), r(256), r(256), 60 + r(196), r(256), r(256) }); add(tree(depth - 1)); return v; }
        const auto a = tree(depth - 1), b = tree(depth - 1); const int hi = r(256), lo = r(3) ? std::max(0, hi - r(20)) : r(256);
        if (kind == 7 || a.size() > 255) { const int pad = r(5); const int na = r(2), n = na ? 0 : int(b.size()), f = na ? int(a.size()) : 0; put({ 35 + r(3), hi, lo, (n + pad) >> 8, n + pad, (f + pad) >> 8, f + pad }); for (int i = 0; i < pad; i++) put({ 255 }); add(na ? a : b); add(na ? b : a); return v; }
        if (kind < 10) { put({ 32 + r(3), hi, int(a.size()) }); add(a); add(b); return v; }
        put({ 16 + r(13), hi, lo, int(a.size()) }); add(a); add(b); return v;
    };
    c.r1.u64 = stack; PPC_STORE_U8(0x82D55311, 0);
    for (int it = 0; it < count; it++)
    {
        if (it % 16 == 0) { do t = tree(4 + r(8)); while (t.size() > 60000); memcpy(base + code, t.data(), t.size()); }
        const int capacity = r(3) ? 512 : r(4), start = r(capacity + 1); PPC_STORE_U32(self, results); const int size = r(3) ? 1 << (16 + r(7)) : 1 << r(24);
        for (int i = 0; i < 3; i++)
        {
            const int lo = r(1 << 24) - (r(4) ? 0 : 1 << 22), hi = lo + r(size); PPC_STORE_U32(self + 16 + i * 4, hi); PPC_STORE_U32(self + 32 + i * 4, lo);
            PPC_STORE_U32(state + i * 4, (hi >> 16) + 1); PPC_STORE_U32(state + 16 + i * 4, lo >> 16); PPC_STORE_U32(state + 32 + i * 4, 0);
        }
        for (int i = 44; i < 56; i += 4) PPC_STORE_U32(state + i, 0); PPC_STORE_U32(state + 44, r(2) ? 0 : g());
        std::vector<uint32_t> found[2]; for (int k = 0; k < 2; k++)
        {
            PPC_STORE_U32(results, data); PPC_STORE_U32(results + 4, start); PPC_STORE_U32(results + 8, capacity | 0x80000000); memset(base + data, 0xCC, 0x4000);
            c.r3.u64 = self; c.r4.u64 = state; c.r5.u64 = code; (k ? sub_82ABE640_n : sub_82ABE640_o)(c, base);
            for (uint32_t i = 0; i < 0x1000; i++) found[k].push_back(PPC_LOAD_U32(data + i * 4)); for (uint32_t i = 0; i < 0x400; i += 4) found[k].push_back(PPC_LOAD_U32(self + i));
            if (c.r1.u32 != stack) { puts("BAD: stack"); return 1; }
        }
        const int n = PPC_LOAD_U32(results + 4) - start; keys += n; empty += n == 0; if (n + start > 0x1000) { puts("tree too large for the test"); return 2; }
        if (found[0] != found[1]) { printf("BAD: case %d, %d keys\n", it, n); return 1; }
    }
    printf("ok: %d queries, %.1f keys each, %zu empty, array grown %zu times\n", count, double(keys) / count, empty, s_grown);
}
