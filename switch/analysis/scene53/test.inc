
static size_t s_found; static std::vector<int> s_hits;
// The virtual functions the scene calls: 0xF0000001 bounds of an object, 0xF0000002 a hit of a query.
void TestCall(PPCContext& ctx, uint8_t* base, unsigned t)
{
    if (t == 0xF0000001) { uint32_t o = ctx.r3.u32, r = ctx.r4.u32; float c = float((o >> 4) % 900); uint32_t lo, hi; float a = c, b = c + 1; memcpy(&lo, &a, 4); memcpy(&hi, &b, 4);
        for (int i = 0; i < 4; i++) { PPC_STORE_U32(r + i * 4, lo); PPC_STORE_U32(r + 16 + i * 4, hi); } ctx.r3.u64 = 1; }
    else if (t == 0xF0000002) { s_found++; uint32_t id = ctx.r6.u32; if (id >= s_hits.size()) s_hits.resize(id + 1); s_hits[id]++; ctx.r3.u64 = 1; }
    else ctx.r3.u64 = 0;
}
int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    mem = (uint8_t*)VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_READWRITE); uint8_t* base = mem; VirtualAlloc(mem, 0x200000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc(mem + 0x82000000, 0x1200000, MEM_COMMIT, PAGE_READWRITE); FILE* f = fopen("../dump/image.bin", "rb"); if (!f) return 9; fread(mem + 0x82000000, 1, 0x1200000, f); fclose(f);
    PPCContext c{}; c.fpscr.loadFromHost(); auto call = [&](PPCFunc* fn, uint32_t a, uint32_t b = 0, uint32_t d = 0, uint32_t e = 0) { c.r1.u64 = 0x180000; c.r13.u64 = 0x20000; c.r3.u64 = a; c.r4.u64 = b; c.r5.u64 = d; c.r6.u64 = e; c.r7.u64 = 0; c.r8.u64 = 0; fn(c, mem); return c.r3.u32; };
    s_heap = call(sub_82535588, 2, 0, 0x100000, 0x10000); auto alloc = [&](uint32_t n) { uint32_t p = call(sub_82535B38, s_heap, 0, n); memset(mem + p, 0, n); return p; };
    PPC_STORE_U32(0x82D50000 - 19772, 0x1000); // a global object, its functions do nothing
    uint32_t vt = 0x2000; PPC_STORE_U32(vt + 8, 0xF0000001); PPC_STORE_U32(0x3000 + 4, 0xF0000002);
    uint32_t bounds = 0x4000; float lo = 0, hi = 1000; uint32_t u; for (int i = 0; i < 4; i++) { memcpy(&u, &lo, 4); PPC_STORE_U32(bounds + i * 4, u); memcpy(&u, &hi, 4); PPC_STORE_U32(bounds + 16 + i * 4, u); }
    memcpy(mem + 0x5000, "test", 5); uint32_t scene = alloc(368); call(sub_8258F680, scene, 0x5000, bounds); call(sub_825903C8, scene); printf("pool limit %u, table %u\n", L(scene + 184), (L(scene + 276) - L(scene + 272)) / 4);
    std::vector<uint32_t> objects, guards; int bad = 0;
    auto header = [&] { uint32_t p = L(scene + 272) - 16, n = p + PPC_LOAD_U16(p) * 16; return PPC_LOAD_U16(n + 2) == PPC_LOAD_U16(p); };
    for (int round = 0; round < 3; round++)
    {
        for (int i = 0; i < 6000; i++) { uint32_t o = alloc(144); PPC_STORE_U32(o, vt); PPC_STORE_U32(o + 4, 5); PPC_STORE_U32(0x6000, o); call(sub_8258D360, scene, 0x6000); objects.push_back(o);
            if (!header() && !bad++) printf("round %d: object %d, number %u: the header of the block after the table is overwritten\n", round, i, L(o + 16)); }
        std::vector<bool> used(20000); int twice = 0, noNode = 0, wrong = 0; for (uint32_t o : objects) { uint32_t id = L(o + 16); if (used[id]) twice++; used[id] = true; noNode += L(o + 20) == 65535; wrong += L(L(scene + 272) + id * 4) != o; }
        s_hits.assign(20000, 0); s_found = 0; PPC_STORE_U32(0x7000, 0x3000); call(sub_825B8C08, L(scene + 176), bounds, 0x7000); size_t missed = 0; for (uint32_t o : objects) missed += s_hits[L(o + 16)] == 0;
        printf("round %d: %u objects, most %u, same number twice %d, not in the table %d, without a node %d, query finds %zu, misses %zu\n", round, L(scene + 316), L(scene + 180), twice, wrong, noNode, s_found, missed); bad += twice + wrong + noNode + missed;
        std::mt19937 g(round); std::shuffle(objects.begin(), objects.end(), g); size_t keep = round == 2 ? 0 : 500; while (objects.size() > keep) { call(sub_8258FFF0, scene, objects.back()); objects.pop_back(); if (!header()) bad++; }
    }
    uint32_t now, most, listed; SwitchSceneObjects(now, most, listed); printf("log line: scene objects %u (most %u)\n", now, most);
    printf("%s, %u objects left\n", bad ? "BAD" : "ok", L(scene + 316)); return bad != 0;
}
