// smolv_decode in.spv out.spv : decode SMOL-V (as stored in shader_cache) to plain SPIR-V
#include "smolv.h"
#include <cstdio>
#include <vector>
int main(int c, char** v) {
    if (c < 3) return 2;
    FILE* f = fopen(v[1], "rb"); if (!f) return 1;
    std::vector<unsigned char> in; unsigned char b[4096]; size_t n;
    while ((n = fread(b, 1, sizeof b, f))) in.insert(in.end(), b, b + n);
    fclose(f);
    std::vector<unsigned char> out(smolv::GetDecodedBufferSize(in.data(), in.size()));
    if (!smolv::Decode(in.data(), in.size(), out.data(), out.size())) return 3;
    f = fopen(v[2], "wb"); fwrite(out.data(), 1, out.size(), f); fclose(f);
}
