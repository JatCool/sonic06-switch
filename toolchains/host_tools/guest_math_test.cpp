// Host check of MarathonRecomp/os/switch/guest_math_switch.cpp against the recompiled originals.
// ref.inc: the PPC_FUNC_IMPL bodies of sub_82168C48, sub_82272648 and sub_825A1490 copied from generated/ppc/ppc_recomp.*.cpp.
// clang++ -target x86_64-w64-mingw32 -std=c++20 -O2 -march=haswell -w -I<generated ppc dir with ppc_config.h> -I tools/XenonRecomp/XenonUtils
//   -I tools/XenonRecomp/thirdparty/simde -I tools/XenonRecomp/thirdparty -I MarathonRecomp/os/switch guest_math_test.cpp -static
// Expected: 825A1490 0 differ; the matrices differ only where terms cancel (a few % by 1 ulp).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <random>
#include "ppc_config.h"
#include "ppc_context.h"
#include "ref.inc"
#include "guest_math_switch.cpp"
alignas(64) static uint8_t mem[65536];
static PPCContext c1,c2; std::mt19937 rng(1);
static float rnd(int mode){ std::uniform_real_distribution<float>u(-1,1); float v=u(rng); if(mode==1)v*=std::pow(2.0f,float(int(rng()%40)-20)); if(mode==2)v*=20000; if(mode==0&&rng()%4==0)v=float(int(rng()%3)-1); return v; }
static void put(uint32_t a,float f){uint32_t x;memcpy(&x,&f,4);x=__builtin_bswap32(x);memcpy(mem+a,&x,4);}
static uint32_t get(uint32_t a){uint32_t x;memcpy(&x,mem+a,4);return __builtin_bswap32(x);}
typedef void(*Fn)(PPCContext&__restrict,uint8_t*);
static void run(const char*n,Fn ref,Fn mine,int outs,int bcount,bool box){
 for(int mode=0;mode<3;mode++){ long total=0,diff=0,big=0;double worst=0; for(int it=0;it<300000;it++){
  uint32_t a=0x1000+(box?8*(rng()%2):0)*1,b=0x2000,d=0x3000; int alias=box?0:rng()%3;
  for(int i=0;i<16;i++)put(a+i*4,(i%4==3&&mode==0&&!box)?(i==15):rnd(mode)); for(int i=0;i<bcount;i++)put(b+i*4,rnd(mode));
  if(box)put(a+60,30.f);
  static uint8_t save[0x3000]; memcpy(save,mem+0x1000,0x3000); uint32_t dst=alias==1?a:alias==2?b:d;
  for(int k=0;k<2;k++){PPCContext&c=k?c2:c1; c.r1.u64=0x8000;c.r3.u64=dst;c.r4.u64=box?a:(a);c.r5.u64=b; memcpy(mem+0x1000,save,0x3000); (k?mine:ref)(c,mem); static uint32_t r[32]; 
   double scale=0; for(int i=0;i<outs;i++){uint32_t v=get(dst+i*4); if(!k)r[i]=v; else {total++; if(v!=r[i]&&!((v|r[i])<<1==0)){diff++; int64_t e=llabs((int64_t)(int32_t)v-(int32_t)r[i]); if(e>1)big++; float x,y;memcpy(&x,&v,4);memcpy(&y,&r[i],4); double rel=std::fabs((double)x-y)/(std::fabs((double)y)+1e-30); if(!(rel<worst))worst=rel;}}}}
 } printf("%s mode %d: %ld values, %ld differ (%.3f%%), >1ulp %ld, worst rel %.3g\n",n,mode,total,diff,100.0*diff/total,big,worst);} }
int main(){ c1.fpscr.loadFromHost();c2.fpscr.loadFromHost();
 run("82168C48",__imp__sub_82168C48,sub_82168C48,16,16,false); run("82272648",__imp__sub_82272648,sub_82272648,16,16,false); run("825A1490",__imp__sub_825A1490,sub_825A1490,8,32,true); }
