#define __builtin_assume(x) ((void)0)
#define __builtin_rotateleft64(x,n) (((x)<<((n)&63))|((x)>>((64-(n))&63)))
#define __builtin_rotateleft32(x,n) (((x)<<((n)&31))|((x)>>((32-(n))&31)))
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <bitset>
#include <vector>
#include <random>
#include <chrono>
struct PPCContext; void TestCall(PPCContext& ctx, unsigned char* base, unsigned target);
#define PPC_CALL_INDIRECT_FUNC(x) TestCall(ctx, base, x)
#include "../gen42/on/ppc_recomp_shared.h"
#include <windows.h>
void TestCall(PPCContext&, uint8_t*, unsigned t) { printf("indirect %x\n", t); exit(3); }
