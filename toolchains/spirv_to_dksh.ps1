<#
 spirv_to_dksh.ps1 - plain SPIR-V (DEKO3D cbuffer variant, see shader_common_deko.h) -> wrapped deko3d DKSH
   spirv-cross (Vulkan GLSL 460) -> text post-pass (this file) -> uam; output = DkshWrapperHeader + DKSH
   (contract: MarathonRecomp/gpu/plume_deko3d_shader.h: UBO 0/1/2 = vertex/pixel/shared constants, UBO 3 = spec
   constants, SSBO 0 = conditional survey buffer, bindless texture handle = image | sampler<<20).
 usage: spirv_to_dksh.ps1 -In x.spv -Out x.dksh [-KeepGlsl]
        spirv_to_dksh.ps1 -InDir spvdir -OutDir dir [-Jobs N] [-SpirvCross exe] [-Uam exe]   (all *.spv, parallel)
#>
param([string]$In,[string]$Out,[string]$InDir,[string]$OutDir,[switch]$KeepGlsl,[int]$Jobs=[Environment]::ProcessorCount,
      [string]$SpirvCross="D:\MarathonRecomp\thirdparty\vcpkg\installed\x64-windows-static\tools\spirv-cross\spirv-cross.exe",
      [string]$Uam="C:\devkitPro\tools\bin\uam.exe")
$ErrorActionPreference='Stop'
$cs = @'
using System; using System.IO; using System.Linq; using System.Text; using System.Text.RegularExpressions; using System.Collections.Generic;
public static class DekoPost {
  // byte bases inside ConstMem: VS consts, PS consts, shared consts (+320 = spec constants uint)
  const string VS="0u", PS="4096u", SH="7680u", SPEC="8000u";
  static bool IsRead(int interpolator){ return interpolator<=8||interpolator==16||interpolator==17; }
  static int Close(string s,int open,char o,char c){int d=0;for(int i=open;i<s.Length;i++){if(s[i]==o)d++;else if(s[i]==c){d--;if(d==0)return i;}}throw new Exception("unbalanced");}
  static List<string> Args(string s){var r=new List<string>();int d=0,st=0;for(int i=0;i<s.Length;i++){char ch=s[i];if(ch=='('||ch=='[')d++;else if(ch==')'||ch==']')d--;else if(ch==','&&d==0){r.Add(s.Substring(st,i-st).Trim());st=i+1;}}r.Add(s.Substring(st).Trim());return r;}
  public static string Run(string g, bool isFrag, bool depthOnly, out byte[] remap){ remap=new byte[32]; for(int q=0;q<32;q++)remap[q]=0xFF;
    // push constant block -> literal bases
    var pc=Regex.Match(g,@"layout\(push_constant[^)]*\)\s*uniform\s+\w+\s*\{[^}]*\}\s*(\w+);");
    if(pc.Success && !pc.Value.Contains("uint64_t")){ // engine shader: plain push-constant struct -> UBO binding 1
      g=g.Replace(pc.Value,pc.Value.Replace("push_constant, std430","std140, binding = 1")); pc=Match.Empty; }
    if(pc.Success){string n=pc.Groups[1].Value; g=g.Replace(pc.Value,"");
      g=g.Replace(n+"._m0","("+VS+")").Replace(n+"._m1","("+PS+")").Replace(n+"._m2","("+SH+")").Replace(n+".VertexShaderConstants","("+VS+")").Replace(n+".PixelShaderConstants","("+PS+")").Replace(n+".SharedConstants","("+SH+")");}
    // buffer_reference decls
    g=Regex.Replace(g,@"layout\(buffer_reference\)\s*buffer\s+\w+;\r?\n","");
    g=Regex.Replace(g,@"layout\(buffer_reference[^)]*\)\s*buffer\s+\w+\s*\{[^}]*\};\r?\n","");
    // pointer variables: "uintPointer _5 = uintPointer(expr);" -> "uint _5 = expr;"
    var ptrVars=new Dictionary<string,string>();
    g=Regex.Replace(g,@"\b(uint|int|float|vec2|vec4|ivec2|uvec2|ivec4|uvec4|bool)Pointer\s+(_\d+)\b",m=>{ptrVars[m.Groups[2].Value]=m.Groups[1].Value;return "uint "+m.Groups[2].Value;});
    // pointer var assigned from another expr later (non-decl): handle "_5 = vec4Pointer(x);"
    // inline Pointer(expr).value
    var sb=new StringBuilder(); int p=0;
    var rx=new Regex(@"\b(uint|int|float|vec2|vec4|ivec2|uvec2|ivec4|uvec4|bool)Pointer\(");
    while(true){var m=rx.Match(g,p); if(!m.Success){sb.Append(g,p,g.Length-p);break;}
      int open=m.Index+m.Length-1; int close=Close(g,open,'(',')');
      string inner=g.Substring(open+1,close-open-1);
      sb.Append(g,p,m.Index-p);
      if(g.Substring(close+1).StartsWith(".value")){ sb.Append("ld_"+m.Groups[1].Value+"("+inner+")"); p=close+1+6; }
      else { sb.Append("uint("+inner+")"); p=close+1; } // pointer used as value (assignment)
    }
    g=sb.ToString();
    foreach(var kv in ptrVars) g=Regex.Replace(g,@"\b"+kv.Key+@"\.value\b","ld_"+kv.Value+"("+kv.Key+")");
    // 64-bit -> 32-bit address math
    g=g.Replace("uint64_t","uint").Replace("int64_t","int");
    g=Regex.Replace(g,@"\b(\d+)ul\b","$1u");
    g=g.Replace("nonuniformEXT(","(");
    // texture heaps -> bindless handles
    var heaps=new Dictionary<string,string>(); string sampHeap=null;
    foreach(Match m in Regex.Matches(g,@"layout\([^)]*\)\s*uniform\s+(texture2DArray|texture2D|textureCube|sampler)\s+(\w+)\[\];\r?\n")){
      string t=m.Groups[1].Value,n=m.Groups[2].Value;
      if(t=="sampler") sampHeap=n; else heaps[n]= t=="texture2D"?"sampler2D":t=="texture2DArray"?"sampler2DArray":"samplerCube";
      g=g.Replace(m.Value,"");}
    sb=new StringBuilder(); p=0;
    var rc=new Regex(@"\b(sampler2DArray|sampler2D|samplerCube)\((\w+)\[");
    // combined: sampler2D(heap[T], samp[S])
    while(true){var m=rc.Match(g,p); if(!m.Success||!heaps.ContainsKey(m.Groups[2].Value)){ if(!m.Success){sb.Append(g,p,g.Length-p);break;} sb.Append(g,p,m.Index+m.Length-p); p=m.Index+m.Length; continue;}
      int open=g.IndexOf('(',m.Index); int close=Close(g,open,'(',')');
      var a=Args(g.Substring(open+1,close-open-1));
      string t=a[0].Substring(a[0].IndexOf('[')+1); t=t.Substring(0,t.LastIndexOf(']'));
      string s=a[1].Substring(a[1].IndexOf('[')+1); s=s.Substring(0,s.LastIndexOf(']'));
      sb.Append(g,p,m.Index-p); sb.Append(m.Groups[1].Value+"(uvec2(("+t+") | (("+s+") << 20u), 0u))"); p=close+1;}
    g=sb.ToString();
    // bare heap[T] (textureSize/texelFetch)
    foreach(var h in heaps){ var rb=new Regex(@"\b"+h.Key+@"\[");
      sb=new StringBuilder(); p=0;
      while(true){var m=rb.Match(g,p); if(!m.Success){sb.Append(g,p,g.Length-p);break;}
        int open=m.Index+m.Length-1; int close=Close(g,open,'[',']');
        sb.Append(g,p,m.Index-p); sb.Append(h.Value+"(uvec2(("+g.Substring(open+1,close-open-1)+"), 0u))"); p=close+1;}
      g=sb.ToString(); }
    // spec constant -> runtime uint in ConstMem; dependent consts -> #define
    var sc=Regex.Match(g,@"layout\(constant_id\s*=\s*0\)\s*const\s+uint\s+(\w+)\s*=\s*\d+u;\r?\n");
    var dep=new List<string>();
    if(sc.Success){ dep.Add(sc.Groups[1].Value); g=g.Replace(sc.Value,"#define "+sc.Groups[1].Value+" ld_uint("+SPEC+")\n");
      bool ch=true; while(ch){ch=false; foreach(Match m in Regex.Matches(g,@"^const\s+(?:uint|int|bool|float)\s+(\w+)\s*=\s*(.*);\r?$",RegexOptions.Multiline)){
        foreach(var d in dep.ToArray()) if(Regex.IsMatch(m.Groups[2].Value,@"\b"+d+@"\b")){ g=g.Replace(m.Value,"#define "+m.Groups[1].Value+" ("+m.Groups[2].Value+")"); dep.Add(m.Groups[1].Value); ch=true; break; } if(ch)break; } } }
    // misc
    g=Regex.Replace(g,@"spirv_instruction\([^\n]*\n","");
    g=g.Replace("spvNMax(","max(").Replace("spvNMin(","min(");
    g=Regex.Replace(g,@"#if defined\(GL_ARB_gpu_shader_int64\)[\s\S]*?#endif\r?\n","");
    g=Regex.Replace(g,@"#if defined\(GL_EXT_control_flow_attributes\)[\s\S]*?#endif\r?\n","");
    g=Regex.Replace(g,@"#define SPIRV_CROSS_\w+\r?\n","");
    g=Regex.Replace(g,@"^#extension .*\r?\n","",RegexOptions.Multiline);
    g=Regex.Replace(g,@"SPIRV_CROSS_(FLATTEN|BRANCH|UNROLL|LOOP)\s*","");
    g=Regex.Replace(g,@"set\s*=\s*\d+\s*,\s*","");
    g=Regex.Replace(g,@"^#version 460\r?\n","",RegexOptions.Multiline);
    // centroid only matters with MSAA, which the deko3d backend doesn't offer. Suspected (white specks in 4x8 pixel
    // blocks on tiny triangles) of extrapolating attributes; restore it if MSAA is ever enabled.
    if(isFrag) g=Regex.Replace(g,@"\bcentroid in ","in ");
    // 1 (well inside) and not 0, which is right on the clip boundary. Only [0] is written: the backend enables no other
    // clip distance (Deko3DCommandList::updateClipMask).
    var clip=Regex.Match(g,@"gl_ClipDistance\[0u?\] = (\w+);");
    if(clip.Success) g=Regex.Replace(g,@"\b"+clip.Groups[1].Value+@" = 0\.0;",clip.Groups[1].Value+" = 1.0;"); // clip plane off
    // Every guest vertex shader writes all 18 interpolators, mostly zeros, and the GPU pays for each on every vertex.
    // Keep those some pixel shader reads (the frag branch checks); with no pixel shader (shadow map) none are read.
    if(isFrag){ foreach(Match m in Regex.Matches(g,@"layout\(location = (\d+)\)[^;\n]*\bin ")) if(!IsRead(int.Parse(m.Groups[1].Value))) throw new Exception("pixel shader reads interpolator "+m.Groups[1].Value+": extend IsRead"); }
    else g=Regex.Replace(g,@"layout\(location = (\d+)\) out (vec4 \w+;)",m=>!depthOnly&&IsRead(int.Parse(m.Groups[1].Value))?m.Value:m.Groups[2].Value);
    if(!isFrag){ var locs=new SortedSet<int>(); foreach(Match m in Regex.Matches(g,@"layout\(location = (\d+)\) (?:centroid )?in ")) locs.Add(int.Parse(m.Groups[1].Value));
      var map=new Dictionary<int,int>(); int k=0; foreach(var l in locs) map[l]=k++;
      g=Regex.Replace(g,@"layout\(location = (\d+)\) in ",m=>"layout(location = "+map[int.Parse(m.Groups[1].Value)]+") in ");
      foreach(var kv in map){ if(kv.Key>=32) throw new Exception("vertex input location >= 32"); remap[kv.Key]=(byte)kv.Value; } }
    string pre=@"#version 460
#extension GL_ARB_bindless_texture : require
layout(std140, binding = 0) uniform ConstMem { vec4 cm[512]; };
uint ld_uint(uint a){ return floatBitsToUint(cm[a>>4u][(a>>2u)&3u]); }
int ld_int(uint a){ return int(ld_uint(a)); }
bool ld_bool(uint a){ return ld_uint(a)!=0u; }
float ld_float(uint a){ return cm[a>>4u][(a>>2u)&3u]; }
vec4 ld_vec4(uint a){ return cm[a>>4u]; }
ivec4 ld_ivec4(uint a){ return floatBitsToInt(cm[a>>4u]); }
uvec4 ld_uvec4(uint a){ return floatBitsToUint(cm[a>>4u]); }
vec2 ld_vec2(uint a){ vec4 v=cm[a>>4u]; return ((a&8u)!=0u)? v.zw : v.xy; }
ivec2 ld_ivec2(uint a){ return floatBitsToInt(ld_vec2(a)); }
uvec2 ld_uvec2(uint a){ return floatBitsToUint(ld_vec2(a)); }
";
    if(!g.Contains("ld_")) pre="#version 460\n#extension GL_ARB_bindless_texture : require\n"; // cbuffer (non-__spirv__) variant: real UBOs b0/b1/b2, no ConstMem emulation
    return pre+g;
  }
}
public static class DekoConv {
  static string Exec(string exe,string args,out int code){
    var psi=new System.Diagnostics.ProcessStartInfo(exe,args){UseShellExecute=false,RedirectStandardOutput=true,RedirectStandardError=true,CreateNoWindow=true,StandardOutputEncoding=Encoding.UTF8};
    using(var p=System.Diagnostics.Process.Start(psi)){
      var err=p.StandardError.ReadToEndAsync(); string o=p.StandardOutput.ReadToEnd(); p.WaitForExit(); code=p.ExitCode; return code==0?o:o+err.Result; } }
  // uam schedules some instruction pairs for dual issue (stall count 0 in the Maxwell control words), from an
  // experimental Mesa branch that never landed. Character shaders came out with blocks of wrong pixels (holes in
  // Robert's hair, white specks) that moved with unrelated code changes. A longer stall is always legal: make it 1.
  static void NoDualIssue(byte[] d){
    uint ctl=BitConverter.ToUInt32(d,8), codeSz=BitConverter.ToUInt32(d,12), progs=BitConverter.ToUInt32(d,16);
    uint entry=BitConverter.ToUInt32(d,(int)progs+4), cbOff=BitConverter.ToUInt32(d,(int)progs+12), cbSz=BitConverter.ToUInt32(d,(int)progs+16);
    long start=ctl+entry+0x50, /* after the 0x50-byte program header */ end=ctl+(cbSz!=0?cbOff:codeSz);
    if(BitConverter.ToUInt32(d,20)!=1||start%32!=0||end>d.Length) throw new Exception("unexpected DKSH layout");
    for(long p=start;p+32<=end;p+=32){
      ulong s=BitConverter.ToUInt64(d,(int)p), o=s;
      for(int k=0;k<3;k++){ ulong c=(s>>(21*k))&0x1FFFFUL; if((c&15)==0) s|=1UL<<(21*k); }
      if(s!=o) Array.Copy(BitConverter.GetBytes(s),0,d,p,8); } }
  // plain SPIR-V file -> wrapped DKSH (contract: MarathonRecomp/gpu/plume_deko3d_shader.h). Returns null on success.
  public static string One(string spv,string outFile,string spirvCross,string uam,bool keepGlsl){
    try{
      int c; string g=Exec(spirvCross,"\""+spv+"\" --version 460 --vulkan-semantics --flip-vert-y",out c);
      if(c!=0) return "spirv-cross: "+g;
      bool frag=!g.Contains("gl_Position"); string stage=frag?"frag":"vert";
      // A vertex shader is followed by its depth-only variant.
      using(var f=new FileStream(outFile,FileMode.Create)) foreach(bool depthOnly in frag?new[]{false}:new[]{false,true}){
        byte[] remap; string s=DekoPost.Run(g,frag,depthOnly,out remap);
        string glsl=Path.ChangeExtension(outFile,(depthOnly?".depth.":".")+stage+".glsl"); File.WriteAllText(glsl,s);
        string raw=outFile+".raw";
        string r=Exec(uam,"-s "+stage+" -o \""+raw+"\" \""+glsl+"\"",out c);
        if(c!=0||!File.Exists(raw)) return "uam failed for "+glsl+"\n"+r;
        byte[] dk=File.ReadAllBytes(raw); File.Delete(raw); if(!keepGlsl) File.Delete(glsl);
        NoDualIssue(dk);
        var w=new BinaryWriter(f); w.Write((uint)0x4B44524D); w.Write((uint)dk.Length); w.Write(remap); w.Write(dk); }
      return null;
    }catch(Exception e){ return e.ToString(); } }
  public static int All(string inDir,string outDir,string spirvCross,string uam,bool keepGlsl,int jobs,out string errors){
    var files=Directory.GetFiles(inDir,"*.spv"); var errs=new System.Collections.Concurrent.ConcurrentBag<string>();
    System.Threading.Tasks.Parallel.ForEach(files,new System.Threading.Tasks.ParallelOptions{MaxDegreeOfParallelism=jobs},f=>{
      string e=One(f,Path.Combine(outDir,Path.GetFileNameWithoutExtension(f)+".dksh"),spirvCross,uam,keepGlsl);
      if(e!=null) errs.Add(Path.GetFileName(f)+": "+e); });
    errors=string.Join("\n",errs); return files.Length-errs.Count; }
}
'@
Add-Type -TypeDefinition $cs -ReferencedAssemblies System.Core
if($InDir){
  New-Item -ItemType Directory -Force $OutDir | Out-Null
  $sw=[Diagnostics.Stopwatch]::StartNew(); $errs=''
  $ok=[DekoConv]::All($InDir,$OutDir,$SpirvCross,$Uam,[bool]$KeepGlsl,$Jobs,[ref]$errs)
  "$ok shaders converted in $($sw.Elapsed)"
  if($errs){ Write-Error $errs; exit 1 }
} else {
  $e=[DekoConv]::One($In,$Out,$SpirvCross,$Uam,[bool]$KeepGlsl); if($e){ Write-Error $e; exit 1 }
}
